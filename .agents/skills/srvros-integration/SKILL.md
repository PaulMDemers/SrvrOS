---
name: srvros-integration
description: Build, test, or coordinate SrvrOS changes across its SrvrUI, SrvrApps, and SrvrPorts pins, including choosing the matched revision set and local validation.
---

Read [repository organization](../../../docs/repository-organization.md) for
ownership and [testing](../../../docs/testing.md) for the affected host or
guest check. Use `git ls-tree HEAD userspace/widgets userspace/apps ports`
and `git submodule status --recursive` to distinguish recorded pins from the
active checkout. Initialize missing submodules at their recorded revisions.

Keep OS runtime, SDK and image work in SrvrOS. Change the companion repository
that owns the affected source, and build with the paired revisions before
proposing a new gitlink. Publish the dependency commit first. Record the exact
revision set and the host, guest or physical checks that ran. Use a disposable
guest disk for persistence tests and keep the checkout's shared build paths
available to one build or VM harness at a time.

Use [the Ubuntu device guide](../../../docs/ubuntu-device-agent-setup.md)
and the local machine record for physical testing. When a recorded test is
returning to Ubuntu, use the [trial return workflow](../srvros-trial-return/SKILL.md).
