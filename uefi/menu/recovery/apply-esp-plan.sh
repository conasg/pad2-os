#!/bin/sh
# Exact, single-use ESP operation. Never run from installed Linux.
# User-authorized scope: shrink Linux; update the two rehearsed GPT copies;
# write the new empty ESP. No boot image/slot/Android partition writes.
set -eu
export LC_ALL=C
cd /run/pad2-esp
fail() { echo "STOP: $*"; exit 1; }
phase() { echo "$1"; printf '%s\n' "$1" > /run/pad2-esp-phase; }
expect() { [ "$1" = "$2" ] || fail "$3"; }
hash() { sha256sum "$1" | cut -d ' ' -f 1; }
[ "${1:-}" = '--apply-reviewed-esp-plan' ] || fail 'Explicit apply argument required'
[ -f /run/pad2-recovery-ready ] || fail 'Not qualified RAM recovery'
grep -q '^rootfs / rootfs ' /proc/mounts || fail 'Root is not RAM'
! grep -q '^/dev/' /proc/mounts || fail 'A disk filesystem is mounted'
case "$(readlink -f /sys/class/block/sda/device)" in */1d84000.ufshc/*) ;; *) fail 'Wrong controller';; esac
expect "$(blockdev --getsize64 /dev/sda)" 251108786176 'Disk size'
expect "$(blockdev --getss /dev/sda)" 4096 'Sector size'
expect "$(blockdev --getsize64 /dev/sda15)" 117038886912 'Linux partition size'
expect "$(cat /sys/class/block/sda15/start)" 261855232 'Linux partition start'
expect "$(cat /sys/class/block/sda15/size)" 228591576 'Linux partition sectors'
for b in /sys/class/block/sd*; do
  [ -e "$b/dev" ] || continue
  expect "$(blockdev --getro /dev/${b##*/})" 1 'Internal storage not read-only'
done
expect "$(cat /run/pad2-source.status)" 0 'Source checksum incomplete'
expect "$(cut -d ' ' -f 1 /run/pad2-source.sha256)" 3293abb280c5a7a04d05e09030d7955eeb015b6d9bf03acac3f967ab2aa8dd56 'Source differs from verified backup'
expect "$(cat host-backup-verified.sha256)" 3293abb280c5a7a04d05e09030d7955eeb015b6d9bf03acac3f967ab2aa8dd56 'Host backup not reverified'
sha256sum -c files.sha256 || fail 'Staged file hashes'
sha256sum -c tools.sha256 || fail 'Maintenance tool hashes'
expect "$(wc -c < esp-empty.fat32.img | tr -d ' ')" 537899008 'ESP image size'
# Direct readbacks, no pipelines hiding dd failures.
dd if=/dev/sda of=/run/pad2-current-primary.img bs=4096 count=6
expect "$(hash /run/pad2-current-primary.img)" eebca89a9054c6d3bc63b319900bd763699678c661e82572a76bd899e79ca124 'Primary GPT changed'
dd if=/dev/sda of=/run/pad2-current-backup.img bs=4096 skip=61305851 count=5
expect "$(hash /run/pad2-current-backup.img)" d65564aa4db87c394046e4b83042d66fe45c85d54abd1305243b46ec20b08e80 'Backup GPT changed'
/maintenance/dumpe2fs -h /dev/sda15 > /run/pad2-before-superblock.txt 2>&1
grep -q '^Filesystem UUID: *9edddcf0-8018-406b-a5f3-a00ce3699675$' /run/pad2-before-superblock.txt || fail 'Filesystem identity'
grep -q '^Block count: *28573696$' /run/pad2-before-superblock.txt || fail 'Filesystem size changed'
/maintenance/e2fsck -fn /dev/sda15 || fail 'Read-only filesystem precheck'
mkdir /run/pad2-esp-apply.lock || fail 'Operation already attempted: no automatic retry'
# BEGIN MUTATION -- tested independently with injected command failures.
restore_readonly() {
  blockdev --setro /dev/sda15 || echo 'WARNING: Linux read-only restoration failed'
  blockdev --setro /dev/sda || echo 'WARNING: disk read-only restoration failed'
}
trap restore_readonly EXIT
# Preserve the launcher's ignored HUP so a USB-shell disconnect cannot interrupt writes.
trap 'exit 1' INT TERM
phase ENABLE_LINUX_WRITES
blockdev --setrw /dev/sda
blockdev --setrw /dev/sda15
expect "$(blockdev --getro /dev/sda)" 0 'Disk remained read-only'
expect "$(blockdev --getro /dev/sda15)" 0 'Linux remained read-only'
# Stop even on fsck's corrected-filesystem exit code; only clean exit 0 proceeds.
phase FILESYSTEM_PRECHECK
/maintenance/e2fsck -fp /dev/sda15 || fail 'Filesystem precheck did not exit cleanly'
phase SHRINK_FILESYSTEM
/maintenance/resize2fs /dev/sda15 28409856 || fail 'Shrink failed'
phase VERIFY_SHRUNK_FILESYSTEM
/maintenance/e2fsck -fn /dev/sda15 || fail 'Shrunk filesystem check failed'
/maintenance/dumpe2fs -h /dev/sda15 > /run/pad2-after-superblock.txt 2>&1
grep -q '^Filesystem UUID: *9edddcf0-8018-406b-a5f3-a00ce3699675$' /run/pad2-after-superblock.txt || fail 'Filesystem UUID changed'
grep -q '^Block count: *28409856$' /run/pad2-after-superblock.txt || fail 'Wrong shrunk block count'
grep -q '^Block size: *4096$' /run/pad2-after-superblock.txt || fail 'Wrong filesystem block size'
sync
blockdev --setro /dev/sda15
phase WRITE_BACKUP_GPT
dd if=backup.proposed.img of=/dev/sda bs=4096 seek=61305851 count=5 conv=notrunc,fsync
dd if=/dev/sda of=/run/pad2-written-backup.img bs=4096 skip=61305851 count=5
expect "$(hash /run/pad2-written-backup.img)" abede6d5c391515da2bf699da0e55fa04a78e9b1dce2ffc3814643b6738daf20 'Backup GPT readback'
phase WRITE_PRIMARY_GPT
dd if=primary.proposed.img of=/dev/sda bs=4096 count=6 conv=notrunc,fsync
dd if=/dev/sda of=/run/pad2-written-primary.img bs=4096 count=6
expect "$(hash /run/pad2-written-primary.img)" 861e4c8df10a4cc49849635917b3a8786cc2cdd95cf08d5b2b068962bac712e5 'Primary GPT readback'
phase WRITE_NEW_ESP
dd if=esp-empty.fat32.img of=/dev/sda bs=4096 seek=61174528 count=131323 conv=notrunc,fsync
# The ~513 MiB readback lives in RAM; never overwrite the staged source image.
dd if=/dev/sda of=/run/pad2-esp-readback.img bs=4096 skip=61174528 count=131323
expect "$(hash /run/pad2-esp-readback.img)" cbe2e0255e1d8b362348cc5a597628179dabfbeedaf75089068dbfda876d92ff 'ESP readback'
sync
restore_readonly
expect "$(blockdev --getro /dev/sda)" 1 'Disk final read-only state'
expect "$(blockdev --getro /dev/sda15)" 1 'Linux final read-only state'
phase ESP_OPERATION_COMPLETE
# Do not reread partition nodes or mount disks in this session. Reboot only after
# independent host review of the result and fresh metadata readbacks.
