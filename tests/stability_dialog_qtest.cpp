// QTest harness for StabilityDialog (Sprint 3).
//
// Links the real dialog TU headless (QT_QPA_PLATFORM=offscreen) with
// the OBS frontend seam injected via StabilityDialog::Environment.
// The monitor/settings/profile/ladder collaborators are stubbed
// below: dialog presentation is under test, not measurement.

#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QtTest>

#include "monitoring/monitoring-ladder-state.hpp"
#include "profile/profile-module.hpp"
#include "settings/settings-module.hpp"
#include "ui/stability-dialog.hpp"

// --- Collaborator stubs -------------------------------------------------
namespace obs_setup {
namespace monitoring {
StabilityMonitor::StabilityMonitor(QObject *parent)
    : QObject(parent), m_timer(new QTimer(this)) {}
StabilityMonitor::~StabilityMonitor() = default;
int StabilityMonitor::stepSecondsRemaining() const { return -1; }
void StabilityMonitor::start(bool) {}
void StabilityMonitor::cancel() {}
StreamingProbe::~StreamingProbe() = default;
bool savePendingRetest(const PendingRetest &) { return true; }
bool loadPendingRetest(const std::string &, PendingRetest &) {
  return false;
}
void clearPendingRetest(const std::string &) {}
} // namespace monitoring
namespace settings {
bool SettingsManager::applyEncoderPreset(const std::string &) {
  return true;
}
bool SettingsManager::applyConservativeFallback() { return true; }
QualityStepResult
SettingsManager::stepRecordingQualityDown(std::string &from,
                                          std::string &to) {
  from = "HQ";
  to = "Small";
  return QualityStepResult::Stepped;
}
} // namespace settings
namespace profile {
WizardTriggerResult
ProfileManager::triggerAutoConfigWizard(const std::string &) {
  return WizardTriggerResult::Completed;
}
bool ProfileManager::currentProfileIsManaged() { return true; }
} // namespace profile
} // namespace obs_setup

using obs_setup::monitoring::PendingRetest;
using obs_setup::monitoring::TestOutcome;
using obs_setup::ui::StabilityDialog;

namespace {
StabilityDialog::Environment env() {
  StabilityDialog::Environment e;
  e.injected = true;
  e.profileName = QStringLiteral("Untitled");
  e.recordingQuality = QStringLiteral("HQ");
  return e;
}
template <typename T> T *child(QWidget &w, const char *name) {
  auto *found = w.findChild<T *>(QString::fromLatin1(name));
  Q_ASSERT(found);
  return found;
}
TestOutcome outcome(TestOutcome::Kind kind) {
  TestOutcome o;
  o.kind = kind;
  o.originalPreset = "veryfast";
  o.finalPreset = "veryfast";
  o.combinedMode = true;
  o.presetGoverned = true;
  obs_setup::monitoring::AttemptRecord rec;
  rec.attempt = 1;
  rec.preset = "veryfast";
  rec.metrics.totalFrames = 1800;
  rec.metrics.averageFps = 60.0;
  o.attempts.push_back(rec);
  return o;
}
} // namespace

class StabilityDialogQTest : public QObject {
  Q_OBJECT
private slots:
  void combinedIntroShowsStreamingOnlyCheckbox() {
    StabilityDialog dialog(nullptr, env());
    dialog.show();
    QVERIFY(child<QCheckBox>(dialog, "streamingOnlyCheck")->isVisible());
    QVERIFY(child<QLabel>(dialog, "attemptLabel")
                ->text()
                .contains(QStringLiteral("stream and record")));
  }

  // Regression (Mac runbook, 2026-12-20): checkbox missing on
  // stability re-run. Every fresh combined intro must offer it, and
  // re-showing the intro via startCheck() must restore it.
  void checkboxPresentOnEveryCombinedIntro() {
    for (int run = 0; run < 3; ++run) {
      StabilityDialog dialog(nullptr, env());
      dialog.startCheck();
      dialog.show();
      QVERIFY2(child<QCheckBox>(dialog, "streamingOnlyCheck")->isVisible(),
               qPrintable(QStringLiteral("run %1").arg(run)));
    }
    StabilityDialog dialog(nullptr, env());
    dialog.show();
    child<QCheckBox>(dialog, "streamingOnlyCheck")->hide();
    dialog.startCheck();
    QVERIFY(child<QCheckBox>(dialog, "streamingOnlyCheck")->isVisible());
  }

  void sharedEncoderIntroHidesCheckbox() {
    auto e = env();
    e.sharedEncoder = true;
    e.recordingQuality = QStringLiteral("Stream");
    StabilityDialog dialog(nullptr, e);
    dialog.show();
    QVERIFY(!child<QCheckBox>(dialog, "streamingOnlyCheck")->isVisible());
    QVERIFY(child<QLabel>(dialog, "attemptLabel")
                ->text()
                .contains(QStringLiteral("same encoder")));
  }

  void advancedIntroHidesCheckbox() {
    auto e = env();
    e.advanced = true;
    StabilityDialog dialog(nullptr, e);
    dialog.show();
    QVERIFY(!child<QCheckBox>(dialog, "streamingOnlyCheck")->isVisible());
    QVERIFY(child<QLabel>(dialog, "attemptLabel")
                ->text()
                .contains(QStringLiteral("Advanced output mode")));
  }

  void ladderResumeWithBracketedAndNonAsciiProfiles_data() {
    QTest::addColumn<QString>("profile");
    QTest::newRow("bracketed") << QStringLiteral("Test [A] v1.0");
    QTest::newRow("non-ascii") << QStringLiteral("Tëst 🎥");
  }
  void ladderResumeWithBracketedAndNonAsciiProfiles() {
    QFETCH(QString, profile);
    auto e = env();
    e.profileName = profile;
    PendingRetest pending;
    pending.profileName = profile.toStdString();
    pending.stage = "quality";
    pending.fromQuality = "HQ";
    pending.toQuality = "Small";
    e.pending = pending;
    StabilityDialog dialog(nullptr, e);
    dialog.show();
    QVERIFY(child<QLabel>(dialog, "attemptLabel")
                ->text()
                .contains(QStringLiteral("Picking up where you left off")));
    QVERIFY(child<QCheckBox>(dialog, "streamingOnlyCheck")->isVisible());
  }

  void cancelOnIntroRejects() {
    StabilityDialog dialog(nullptr, env());
    dialog.show();
    QVERIFY(dialog.isVisible());
    // result() starts at 0 == Rejected, so asserting it alone is
    // vacuous; the finished signal + visibility prove Cancel closed it.
    QSignalSpy finished(&dialog, &QDialog::finished);
    QTest::mouseClick(child<QPushButton>(dialog, "cancelButton"),
                      Qt::LeftButton);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.at(0).at(0).toInt(),
             static_cast<int>(QDialog::Rejected));
    QVERIFY(!dialog.isVisible());
  }

  void stableResults() {
    StabilityDialog dialog(nullptr, env());
    dialog.show();
    dialog.presentOutcome(outcome(TestOutcome::Kind::Stable));
    QVERIFY(child<QLabel>(dialog, "headingLabel")
                ->text()
                .contains(QStringLiteral("passed")));
    QVERIFY(child<QPushButton>(dialog, "closeButton")->isVisible());
    QVERIFY(!child<QPushButton>(dialog, "fallbackButton")->isVisible());
    QVERIFY(!child<QPushButton>(dialog, "qualityButton")->isVisible());
  }

  void marginalResultsOfferFollowUps() {
    StabilityDialog dialog(nullptr, env());
    dialog.show();
    dialog.presentOutcome(outcome(TestOutcome::Kind::Marginal));
    QVERIFY(child<QLabel>(dialog, "headingLabel")
                ->text()
                .contains(QStringLiteral("borderline")));
    QVERIFY(child<QPushButton>(dialog, "wizardButton")->isVisible());
    QVERIFY(child<QPushButton>(dialog, "fallbackButton")->isVisible());
  }

  void unstableCombinedOffersQualityStep() {
    StabilityDialog dialog(nullptr, env());
    dialog.show();
    dialog.presentOutcome(outcome(TestOutcome::Kind::Unstable));
    QVERIFY(child<QLabel>(dialog, "headingLabel")
                ->text()
                .contains(QStringLiteral("couldn't keep up")));
    QVERIFY(child<QPushButton>(dialog, "qualityButton")->isVisible());
    QVERIFY(child<QPushButton>(dialog, "fallbackButton")->isVisible());
  }

  void unstableAdvancedOffersNoRescue() {
    auto e = env();
    e.advanced = true;
    StabilityDialog dialog(nullptr, e);
    dialog.show();
    auto o = outcome(TestOutcome::Kind::Unstable);
    o.advancedMode = true;
    o.combinedMode = false;
    dialog.presentOutcome(o);
    QVERIFY(!child<QPushButton>(dialog, "fallbackButton")->isVisible());
    QVERIFY(!child<QPushButton>(dialog, "qualityButton")->isVisible());
    QVERIFY(child<QPushButton>(dialog, "wizardButton")->isVisible());
  }

  void busyRefusal() {
    StabilityDialog dialog(nullptr, env());
    dialog.show();
    auto o = outcome(TestOutcome::Kind::Busy);
    o.detail = "recording";
    dialog.presentOutcome(o);
    QVERIFY(child<QLabel>(dialog, "headingLabel")
                ->text()
                .contains(QStringLiteral("busy")));
    QVERIFY(child<QLabel>(dialog, "bodyLabel")
                ->text()
                .contains(QStringLiteral("recording")));
    QVERIFY(!child<QPushButton>(dialog, "fallbackButton")->isVisible());
  }

  void cancelledResults() {
    StabilityDialog dialog(nullptr, env());
    dialog.show();
    dialog.presentOutcome(outcome(TestOutcome::Kind::Cancelled));
    QVERIFY(child<QLabel>(dialog, "headingLabel")
                ->text()
                .contains(QStringLiteral("cancelled")));
  }
};

QTEST_MAIN(StabilityDialogQTest)
#include "stability_dialog_qtest.moc"
