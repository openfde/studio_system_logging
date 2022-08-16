# logd Architecture

The logd daemon is composed of multiple threads. These are reading, processing
and writing log messages from different sources to different sinks.

![logd architecture](doc_images/logd_architecture.png)

* `klogd` consumes messages from `/proc/kmsg` and forward them to the `kernel`
  buffer.
* `kauditd` consumes messages from the kernel netlink audit interface and
  forward them to: `main`, `events` and `/dev/kmsg`. These messages are
  filtered out by `klogd` and are not forwarded to the `kernel` log.
* `writer` provides a generic socket to write to the logs. This is what
  services or applications connect to.
* `reader` provides a generic socket to read the logs. This is used by `logcat`
  to access the logs.

During initialization, both `klogd` and `kauditd` read `/dev/kmsg` to process
any log that has occurred during the boot.

A separate thread named `command` listens to `/dev/socket/logd` for incoming
administrative commands.

Some of these messages transmissions can be controlled by properties (such as
`ro.logd.auditd.main`). See [README.property](README.property) for a
description of these switches.
