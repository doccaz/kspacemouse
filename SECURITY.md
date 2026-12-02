# Security policy

kspacemouse runs as your own user, talks to spacenavd over its local socket, uses the session D-Bus, and reads and
writes `~/.config/kspacemouse/profiles.json`. It needs no extra privileges, and settings are written to
`/etc/spnavrc` by spacenavd itself, never by kspacemouse.

If you find a security problem, please report it privately through GitHub's
[private vulnerability reporting](../../security/advisories/new) on this repository rather than opening a public issue.
Include what you found, how to reproduce it, and the versions involved. You can expect an acknowledgement within a
few days.
