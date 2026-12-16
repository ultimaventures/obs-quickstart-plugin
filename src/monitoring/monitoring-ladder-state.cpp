#include "monitoring-ladder-state.hpp"

#include <algorithm>
#include <filesystem>

#include <obs-module.h>
#include <obs.h>
#include <util/config-file.h>

#include "monitoring-module.hpp"

namespace fs = std::filesystem;

namespace obs_setup {
namespace monitoring {
namespace {

/** Section listing every profile that has a record ("Count" +
 *  "Name0", "Name1", ...). Needed to find stale records: the
 *  config API cannot enumerate sections. */
const char *const kIndexSection = "Index";
/** The first ladder build stored a single shared record under this
 *  section; it is adopted on load when its Profile matches and
 *  retired on the next save/clear for that profile. */
const char *const kLegacySection = "Pending";
/** The per-profile build stored records under "Pending.<profile
 *  name>" sections. Profile names are free-form (brackets, dots,
 *  non-ASCII) and a raw name in an INI section header may not
 *  round-trip through the config parser, so records now live in
 *  positional sections (ladderRecordSection: Record0, Record1, ...)
 *  matching the index order, with the name as the Profile value.
 *  Pending.<name> sections are adopted on load and retired on the
 *  next write, mirroring the legacy adoption. */
std::string oldSectionFor(const std::string &profileName) {
  return "Pending." + profileName;
}

std::string ladderStatePath() {
  char *raw = obs_module_config_path("stability-ladder.ini");
  if (!raw)
    return "";
  std::string path(raw);
  bfree(raw);
  return path;
}

bool openState(config_t **out, bool create) {
  const std::string path = ladderStatePath();
  if (path.empty())
    return false;
  if (create) {
    // config_open creates the FILE, not its parent directories, and
    // the module's plugin_config directory does not exist until
    // something creates it — on a fresh install this write is the
    // something. (Rig-caught 2026-11-08: without this, the first
    // ladder record silently failed to land.)
    std::error_code ec;
    fs::create_directories(fs::u8path(path).parent_path(), ec);
  }
  if (config_open(out, path.c_str(),
                  create ? CONFIG_OPEN_ALWAYS : CONFIG_OPEN_EXISTING) !=
          CONFIG_SUCCESS ||
      !*out)
    return false;
  return true;
}

bool saveState(config_t *config) {
  return config_save_safe(config, "tmp", nullptr) == CONFIG_SUCCESS;
}

std::vector<std::string> readIndex(config_t *config) {
  std::vector<std::string> names;
  const uint64_t count =
      ladderIndexCountCapped(config_get_uint(config, kIndexSection, "Count"));
  for (uint64_t i = 0; i < count; ++i) {
    const std::string key = "Name" + std::to_string(i);
    const char *name = config_get_string(config, kIndexSection, key.c_str());
    if (name && *name)
      names.emplace_back(name);
  }
  return names;
}

void writeIndex(config_t *config, const std::vector<std::string> &names) {
  const uint64_t oldCount =
      ladderIndexCountCapped(config_get_uint(config, kIndexSection, "Count"));
  config_set_uint(config, kIndexSection, "Count",
                  static_cast<uint64_t>(names.size()));
  for (size_t i = 0; i < names.size(); ++i) {
    const std::string key = "Name" + std::to_string(i);
    config_set_string(config, kIndexSection, key.c_str(), names[i].c_str());
  }
  for (uint64_t i = names.size(); i < oldCount; ++i) {
    const std::string key = "Name" + std::to_string(i);
    config_remove_value(config, kIndexSection, key.c_str());
  }
}

/** Reads one record section into out. Returns false when the
 *  section holds no record, or holds one that is not well-formed —
 *  a hand-edited or torn file must not produce a nonsense prompt. */
bool readRecord(config_t *config, const std::string &section,
                PendingRetest &out) {
  const char *profile = config_get_string(config, section.c_str(), "Profile");
  if (!profile || !*profile)
    return false;
  PendingRetest record;
  record.profileName = profile;
  const char *stage = config_get_string(config, section.c_str(), "Stage");
  record.stage = stage ? stage : "";
  const char *from = config_get_string(config, section.c_str(), "FromQuality");
  record.fromQuality = from ? from : "";
  const char *to = config_get_string(config, section.c_str(), "ToQuality");
  record.toQuality = to ? to : "";
  record.remindSuppressed =
      config_get_bool(config, section.c_str(), "RemindSuppressed");
  if (!pendingRetestWellFormed(record.stage, record.fromQuality,
                               record.toQuality)) {
    blog(LOG_WARNING,
         "[Monitoring] Ignoring a malformed ladder record for profile "
         "'%s' (stage '%s')",
         record.profileName.c_str(), record.stage.c_str());
    return false;
  }
  out = record;
  return true;
}

void writeRecord(config_t *config, const std::string &section,
                 const PendingRetest &pending) {
  config_set_string(config, section.c_str(), "Profile",
                    pending.profileName.c_str());
  config_set_string(config, section.c_str(), "Stage", pending.stage.c_str());
  config_set_string(config, section.c_str(), "FromQuality",
                    pending.fromQuality.c_str());
  config_set_string(config, section.c_str(), "ToQuality",
                    pending.toQuality.c_str());
  config_set_bool(config, section.c_str(), "RemindSuppressed",
                  pending.remindSuppressed);
}

void removeRecord(config_t *config, const std::string &section) {
  // No section-removal call in the config API: remove every key the
  // record owns. Readers key off Profile, so an emptied section
  // reads as "no record".
  config_remove_value(config, section.c_str(), "Profile");
  config_remove_value(config, section.c_str(), "Stage");
  config_remove_value(config, section.c_str(), "FromQuality");
  config_remove_value(config, section.c_str(), "ToQuality");
  config_remove_value(config, section.c_str(), "RemindSuppressed");
}

std::string legacyProfile(config_t *config) {
  const char *profile = config_get_string(config, kLegacySection, "Profile");
  return profile ? profile : "";
}

/** Every record in the file, in index order. Reads positional
 *  sections first, adopting a Pending.<name> section (previous
 *  format) or the legacy shared section when the positional one is
 *  absent. Malformed/absent records are skipped. */
std::vector<PendingRetest> readAllRecords(config_t *config) {
  std::vector<PendingRetest> records;
  const std::vector<std::string> names = readIndex(config);
  for (size_t i = 0; i < names.size(); ++i) {
    PendingRetest record;
    const bool found = (readRecord(config, ladderRecordSection(i), record) &&
                        record.profileName == names[i]) ||
                       (readRecord(config, oldSectionFor(names[i]), record) &&
                        record.profileName == names[i]);
    if (found)
      records.push_back(record);
  }
  PendingRetest legacy;
  if (readRecord(config, kLegacySection, legacy) &&
      std::find_if(records.begin(), records.end(), [&](const PendingRetest &r) {
        return r.profileName == legacy.profileName;
      }) == records.end())
    records.push_back(legacy);
  return records;
}

/** Rewrites the whole file from records: positional sections in
 *  order, index to match, and every superseded section retired
 *  (trailing Record<N> beyond the new count, Pending.<name> for
 *  every name the old index or the new records mention, and the
 *  legacy section when its profile is among the records or in
 *  retireNames). */
void writeAllRecords(config_t *config,
                     const std::vector<PendingRetest> &records,
                     const std::vector<std::string> &retireNames) {
  const std::vector<std::string> oldNames = readIndex(config);
  std::vector<std::string> names;
  for (size_t i = 0; i < records.size(); ++i) {
    writeRecord(config, ladderRecordSection(i), records[i]);
    names.push_back(records[i].profileName);
  }
  for (size_t i = records.size(); i < oldNames.size(); ++i)
    removeRecord(config, ladderRecordSection(i));
  for (const std::string &name : oldNames)
    removeRecord(config, oldSectionFor(name));
  for (const std::string &name : names)
    removeRecord(config, oldSectionFor(name));
  for (const std::string &name : retireNames)
    removeRecord(config, oldSectionFor(name));
  const std::string legacy = legacyProfile(config);
  if (!legacy.empty() &&
      (std::find(names.begin(), names.end(), legacy) != names.end() ||
       std::find(retireNames.begin(), retireNames.end(), legacy) !=
           retireNames.end()))
    removeRecord(config, kLegacySection);
  writeIndex(config, names);
}

} // namespace

bool savePendingRetest(const PendingRetest &pending) {
  if (pending.profileName.empty()) {
    blog(LOG_ERROR, "[Monitoring] Ladder record without a profile name");
    return false;
  }
  config_t *config = nullptr;
  if (!openState(&config, true)) {
    blog(LOG_ERROR, "[Monitoring] Could not open the ladder state file");
    return false;
  }
  std::vector<PendingRetest> records = readAllRecords(config);
  const auto it =
      std::find_if(records.begin(), records.end(), [&](const PendingRetest &r) {
        return r.profileName == pending.profileName;
      });
  if (it != records.end())
    *it = pending;
  else
    records.push_back(pending);
  writeAllRecords(config, records, {});
  const bool ok = saveState(config);
  if (!ok)
    blog(LOG_ERROR, "[Monitoring] Could not save the ladder state file");
  config_close(config);
  return ok;
}

bool loadPendingRetest(const std::string &profileName, PendingRetest &out) {
  config_t *config = nullptr;
  if (!openState(&config, false))
    return false;
  bool found = false;
  for (const PendingRetest &record : readAllRecords(config)) {
    if (record.profileName == profileName) {
      out = record;
      found = true;
      break;
    }
  }
  config_close(config);
  return found;
}

void clearPendingRetest(const std::string &profileName) {
  config_t *config = nullptr;
  // Open-existing: clearing when no file exists must not create one.
  if (!openState(&config, false))
    return;
  std::vector<PendingRetest> records = readAllRecords(config);
  records.erase(std::remove_if(records.begin(), records.end(),
                               [&](const PendingRetest &r) {
                                 return r.profileName == profileName;
                               }),
                records.end());
  writeAllRecords(config, records, {profileName});
  if (!saveState(config))
    blog(LOG_ERROR, "[Monitoring] Could not clear the ladder state file");
  config_close(config);
}

void suppressPendingReminder(const std::string &profileName) {
  PendingRetest pending;
  if (!loadPendingRetest(profileName, pending))
    return;
  pending.remindSuppressed = true;
  if (!savePendingRetest(pending))
    blog(LOG_ERROR,
         "[Monitoring] Could not save the silenced reminder for profile "
         "'%s'; the prompt will return next launch",
         profileName.c_str());
}

void dropPendingRetestsForMissingProfiles(
    const std::vector<std::string> &existingProfiles) {
  config_t *config = nullptr;
  // Open-existing: this runs at every launch, and a user who never
  // ran the check must not get a ladder file created for them.
  if (!openState(&config, false))
    return;
  std::vector<PendingRetest> records = readAllRecords(config);
  std::vector<std::string> dropped;
  records.erase(std::remove_if(records.begin(), records.end(),
                               [&](const PendingRetest &r) {
                                 if (std::find(existingProfiles.begin(),
                                               existingProfiles.end(),
                                               r.profileName) !=
                                     existingProfiles.end())
                                   return false;
                                 dropped.push_back(r.profileName);
                                 return true;
                               }),
                records.end());
  for (const std::string &name : dropped)
    blog(LOG_INFO,
         "[Monitoring] Dropped the pending-retest record for profile "
         "'%s': the profile no longer exists",
         name.c_str());
  if (!dropped.empty()) {
    writeAllRecords(config, records, dropped);
    if (!saveState(config))
      blog(LOG_ERROR, "[Monitoring] Could not save the ladder state file");
  }
  config_close(config);
}

} // namespace monitoring
} // namespace obs_setup
