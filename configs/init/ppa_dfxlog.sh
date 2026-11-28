#!/vendor/bin/sh
export PATH=/system/bin:/vendor/bin:/sbin
DEV=/dev/block/by-name/dfx
[ -b "$DEV" ] || DEV=/dev/block/mmcblk0p30
i=0
while [ "$i" -lt 60 ]; do
    i=$((i + 1))
    F=/dev/ppa_dfx.tmp
    {
        echo "===PPA_DFXLOG_TURN $i START==="
        cat /proc/uptime
        getenforce
        echo "---PS---"
        ps -A
        echo "---LOGCAT_HEAD---"
        logcat -d -b all -v threadtime 2>&1 | head -c 1048576
        echo ""
        echo "---LOGCAT_TAIL---"
        logcat -d -b all -v threadtime 2>&1 | tail -c 1572864
        echo ""
        echo "---DMESG---"
        dmesg 2>&1 | tail -c 1048576
        echo ""
        echo "---TOMBSTONES---"
        ls -la /data/tombstones 2>&1
        n=0
        for t in $(ls -t /data/tombstones/tombstone_* 2>/dev/null); do
            case "$t" in
                *.pb) continue ;;
            esac
            [ -f "$t" ] || continue
            echo "===FILE $t==="
            head -c 262144 "$t"
            echo ""
            n=$((n + 1))
            [ "$n" -ge 3 ] && break
        done
        echo "===PPA_DFXLOG_END==="
    } > "$F"
    SZ=$(wc -c < "$F" 2>/dev/null)
    DDERR=$(dd if="$F" of="$DEV" bs=4096 seek=2048 count=2048 2>&1)
    RC=$?
    sync
    echo "ppa_dfxlog turn=$i dev=$DEV rc=$RC sz=$SZ err=$DDERR" > /dev/kmsg
    sleep 4
done
