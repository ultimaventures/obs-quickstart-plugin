# CodeRabbit setup — read the terms before you install anything

This file was seeded by `repo-kit init --coderabbit`, together with
a comments-only `.coderabbit.yaml`. CodeRabbit is an optional,
hosted AI pull-request reviewer. It is not part of repo-kit's gate:
nothing in the gate depends on it, and removing it changes nothing
about how this repo is checked.

- [Before you install: the terms, in plain words](#before-you-install-the-terms-in-plain-words)
- [What "comments-only" does and does not guarantee](#what-comments-only-does-and-does-not-guarantee)
- [Setup: public repositories (free tier)](#setup-public-repositories-free-tier)
- [Private repositories (paid plan)](#private-repositories-paid-plan)
- [Turning it off](#turning-it-off)

## Before you install: the terms, in plain words

Read this section first. It is the part most setup guides put last.

- **The free tier is for public repositories.** CodeRabbit's free
  plan covers open-source (public) repos. Private repos need a
  paid plan — see the private section below.
- **CodeRabbit trains on open-source code.** Its privacy policy
  promises not to train on customers' private code, but carves
  open-source code out of that promise, in its own words:
  "We use OSS to train our systems."
  If this repository is public, assume
  the code CodeRabbit reviews here may be used to train its
  systems. That is the real price of the free tier.
- **"Learnings" are stored by default.** CodeRabbit turns review
  interactions into stored embeddings it calls Learnings, and
  keeps them unless you opt out. The `.coderabbit.yaml` seeded
  with this checklist already opts this repository out
  (`knowledge_base.opt_out: true` — on GitHub that also erases
  this repo's stored Learnings after the next merge to the
  default branch). Step 5 below double-checks it in the
  dashboard, because an organization-level setting can override
  a repository file.
- **Private code is different, but not free of retention.** Per
  the same privacy policy, code from private repositories is not
  used for training. The Learnings storage above still applies on
  paid plans, which is why the opt-out matters there too.

## What "comments-only" does and does not guarantee

The CodeRabbit GitHub App asks for broad permissions, including
write access to repository contents (its fix features need it).
**Those declared permissions cannot be narrowed by the
installer** — GitHub Apps take their permissions as the vendor
declares them; installing lets you choose only *which
repositories* the app may touch.

So "comments-only" here is behaviour, not a permission boundary.
It rests on three things, all of which are yours to control:

1. The seeded `.coderabbit.yaml` switches off every feature
   that writes: fix-commits, CI fixing, merge-conflict
   resolution, test generation, code simplification, automatic
   approvals, label application, and reviewer assignment.
2. Repository selection during install (step 2): the app can
   only ever see the repos you pick.
3. Your branch ruleset: repo-kit's provisioned ruleset governs
   what may merge, whoever or whatever proposes it.

If that trust shape is not acceptable for a repository, do not
install the app on it. A self-hosted reviewer whose token you
control is the alternative shape; CodeRabbit is the hosted one.

## Setup: public repositories (free tier)

1. **Confirm this repo is public.** The free tier and the
   training terms above are written for public code. If the
   repo is private, stop here and use the paid-plan section.
2. **Install the CodeRabbit GitHub App.** Go to
   https://github.com/apps/coderabbitai and choose *Install*.
   When GitHub asks which repositories the app may access,
   choose *Only select repositories* and pick just the public
   repositories you want reviewed. This selection is the real
   scope control — see the section above.
3. **Commit `.coderabbit.yaml`.** CodeRabbit reads its config
   from the repository's default branch. The file seeded next
   to this checklist is comments-only and already opts out of
   Learnings storage; commit it as-is, or edit it knowing that
   turning any finishing touch back on lets CodeRabbit write.
4. **Open a test pull request.** Expect a walkthrough comment
   and inline review comments. Expect *no* commits from
   CodeRabbit, *no* approval or request-changes review from
   it, and *no* labels or reviewers applied by it. If any of
   those happen, a writing feature is enabled somewhere —
   check the organization-level settings in the CodeRabbit
   dashboard, which can override this file.
5. **Verify the Learnings opt-out.** In the CodeRabbit
   dashboard (https://app.coderabbit.ai), open this
   repository's settings and the Learnings page, and confirm
   learnings are off for this repo. Stored learnings can also
   be deleted from that page. The config file's opt-out is the
   primary switch; this step exists because the dashboard is
   where an override would show.
6. **Leave the `CodeRabbit` check advisory.** CodeRabbit posts
   a check/status on each PR. Do not add it to the ruleset's
   required status checks unless you deliberately decide to
   promote it — repo-kit's standard keeps hosted reviewers
   advisory-only.

## Private repositories (paid plan)

Everything in the public setup above applies, with these
differences:

1. **A paid plan is required.** The free tier does not review
   private repositories. Sign up on CodeRabbit's site and pick
   the plan that covers your private repos and seats.
2. **Training:** per CodeRabbit's privacy policy, private-repo
   code is not used to train its systems. That promise is the
   main thing the paid tier buys on the privacy side.
3. **Learnings still apply.** The opt-out in the seeded
   `.coderabbit.yaml` and step 5 of the public setup matter at
   least as much here: paid or not, Learnings are stored by
   default unless opted out.
4. **Same comments-only config, same ruleset advice.** The
   paid plan unlocks the writing features (fix CI, conflict
   resolution); the seeded config keeps them off. Turn one on
   only as a deliberate, per-repo decision.

> **Disclosure — one way to support repo-kit.** If you sign up
> for a paid CodeRabbit plan through the link below, the
> repo-kit maintainer may earn a commission from CodeRabbit,
> at no extra cost to you. That is the link's whole purpose;
> the private-repo path above is documented because the kit's
> comparison found CodeRabbit a reasonable hosted option, not
> because of the commission, and signing up directly on
> CodeRabbit's site instead costs exactly the same.
>
> **AFFILIATE-LINK-NOT-SET** — the maintainer has not added an
> affiliate link yet, so this slot currently links nowhere and
> earns nothing. (Maintainers: replace AFFILIATE-LINK-NOT-SET
> with the real affiliate URL, and keep the disclosure above
> it attached to the link.)

## Turning it off

- Remove the app's access to this repository in GitHub:
  *Settings → Integrations → GitHub Apps → CodeRabbit →
  Configure*, then revoke or restrict its repository access.
  `repo-kit uninstall` does not do this — repo-kit never
  installs the app, and it has no unprovision for anything set
  on GitHub's side.
- Delete `.coderabbit.yaml` if you no longer want the config
  in the repo. (`repo-kit uninstall` removes it for you when
  it is still byte-identical to the seeded template, and
  leaves — and names — it when you have edited it.)
- This checklist is yours once seeded; delete it whenever.
