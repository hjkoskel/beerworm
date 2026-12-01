#!/usr/bin/env bash
# Builds (and optionally uploads) wioworm for Seeed Wio Terminal with arduino-cli
#
#   ./build.sh                  run unit tests, compile
#   ./build.sh -p /dev/ttyACM0  same and upload with bossac over bootloader serial port
#   ./build.sh -u               same and upload by copying UF2 file to bootloader USB drive (no serial port needed)
#                               with -p, sketch running on that port is reset to bootloader first
#
# Environment:
#   FQBN          board (default Seeeduino:samd:seeed_wio_terminal)
#
set -euo pipefail
cd "$(dirname "$0")"

FQBN=${FQBN:-Seeeduino:samd:seeed_wio_terminal}
SEEED_URL=https://files.seeedstudio.com/arduino/package_seeeduino_boards_index.json

PORT=""
UF2=0
while getopts "p:uh" opt; do
	case $opt in
	p) PORT=$OPTARG ;;
	u) UF2=1 ;;
	*) sed -n '2,10p' "$0"; exit 1 ;;
	esac
done

die() { echo "ERROR: $*" >&2; exit 1; }
command -v arduino-cli >/dev/null || die "arduino-cli not found"

# --- Upload port checks (first, so problems show before the slow steps) ---
WIO_VID=2886
WIO_PID_APP=802d  # sketch running, upload resets it to bootloader with 1200 baud touch
WIO_PID_BOOT=002d # bootloader (slide power switch down twice quickly)
MMRULE=/etc/udev/rules.d/99-wio-terminal-no-modemmanager.rules

wio_devices() {
	if command -v lsusb >/dev/null; then
		lsusb -d "$WIO_VID:" 2>/dev/null || true
	else # No usbutils, read sysfs
		local d
		for d in /sys/bus/usb/devices/*; do
			[[ -f $d/idVendor && $(<"$d/idVendor") == "$WIO_VID" ]] && echo "ID $WIO_VID:$(<"$d/idProduct") $(cat "$d/product" 2>/dev/null)"
		done
	fi
}

STORAGEQUIRK="$WIO_VID:$WIO_PID_BOOT:i" # i = usb-storage ignores the device
STORAGECONF=/etc/modprobe.d/wio-terminal-bootloader.conf

# Prints USB interfaces of the Wio Terminal on $PORT that usb-storage driver has claimed
storage_interfaces() {
	local tty dev i
	tty=$(readlink -f "/sys/class/tty/$(basename "$PORT")/device" 2>/dev/null) || return 0
	dev=$(dirname "$tty")
	for i in "$dev"/*:1.*; do
		[[ $(readlink "$i/driver" 2>/dev/null) == */usb-storage ]] && basename "$i"
	done
	return 0
}

port_property() { udevadm info -q property -n "$PORT" 2>/dev/null | sed -n "s/^$1=//p"; }

check_port() {
	local devs
	devs=$(wio_devices)
	echo "USB: ${devs:-no Seeed devices}"
	if [[ -z $devs ]]; then
		die "Wio Terminal not found on USB. Check that it is powered on (switch in middle position) and the cable carries data (not a charge-only cable)"
	elif ! grep -qiE "$WIO_VID:($WIO_PID_APP|$WIO_PID_BOOT)" <<<"$devs"; then
		die "Seeed device found, but not Wio Terminal sketch ($WIO_VID:$WIO_PID_APP) or bootloader ($WIO_VID:$WIO_PID_BOOT) mode. Slide power switch down twice quickly to enter bootloader (blue LED pulses)"
	elif grep -qi "$WIO_VID:$WIO_PID_BOOT" <<<"$devs"; then
		echo "Wio Terminal is in bootloader mode"
	else
		echo "Wio Terminal is running a sketch, upload resets it to bootloader"
	fi

	if [[ ! -e $PORT ]]; then
		local others
		others=$(ls /dev/ttyACM* 2>/dev/null | tr '\n' ' ')
		die "$PORT does not exist. Serial ports found: ${others:-none}"
	fi
	[[ -c $PORT ]] || die "$PORT is not a character device"

	# Port must belong to the Wio Terminal, not to some other USB serial device
	if command -v udevadm >/dev/null; then
		local vid pid
		vid=$(port_property ID_VENDOR_ID)
		pid=$(port_property ID_MODEL_ID)
		if [[ -n $vid && ${vid,,} != "$WIO_VID" ]]; then
			die "$PORT is $vid:$pid ($(port_property ID_MODEL)), not Wio Terminal. Give correct port with -p"
		fi
	fi

	if [[ ! -r $PORT || ! -w $PORT ]]; then
		local group
		group=$(stat -c %G "$PORT")
		echo "ERROR: no read/write permission to $PORT ($(stat -c '%A %U:%G' "$PORT"))" >&2
		if id -nG "$USER" | tr ' ' '\n' | grep -qx "$group"; then
			echo "  you are in group '$group' but this session is not. Log out and in again (or run: newgrp $group)" >&2
		else
			echo "  add yourself to group '$group' and log in again:  sudo usermod -aG $group $USER" >&2
		fi
		exit 1
	fi

	if command -v fuser >/dev/null && fuser "$PORT" >/dev/null 2>&1; then
		die "$PORT is in use by another program (serial monitor?): $(fuser -v "$PORT" 2>&1 | tail -n +2 | awk '{print $NF}' | sort -u | tr '\n' ' ')"
	fi

	# ModemManager probes new serial ports with AT commands. That breaks bossac ("No device found on ttyACM0")
	if command -v systemctl >/dev/null && systemctl is-active -q ModemManager 2>/dev/null &&
		[[ $(port_property ID_MM_DEVICE_IGNORE) != 1 ]]; then
		echo "ModemManager is running and probes $PORT. It disturbs upload (bossac: No device found)."
		echo "Fix: udev rule that makes ModemManager ignore Wio Terminal ($MMRULE)"
		local ans=n
		[[ -t 0 ]] && read -r -p "Install the rule now with sudo? [y/N] " ans
		if [[ ${ans,,} == y* ]]; then
			echo "ATTRS{idVendor}==\"$WIO_VID\", ENV{ID_MM_DEVICE_IGNORE}=\"1\"" | sudo tee "$MMRULE" >/dev/null
			sudo udevadm control --reload-rules
			sudo udevadm trigger --action=add --subsystem-match=tty
			sleep 2
			[[ $(port_property ID_MM_DEVICE_IGNORE) == 1 ]] || die "rule installed but not applied to $PORT, unplug and replug Wio Terminal"
			echo "ModemManager now ignores Wio Terminal"
		else
			echo "  manual install:" >&2
			echo "    echo 'ATTRS{idVendor}==\"$WIO_VID\", ENV{ID_MM_DEVICE_IGNORE}=\"1\"' | sudo tee $MMRULE" >&2
			echo "    sudo udevadm control --reload-rules && sudo udevadm trigger" >&2
			echo "  or stop ModemManager if you do not use a mobile modem: sudo systemctl disable --now ModemManager" >&2
			die "ModemManager would disturb upload"
		fi
	fi
	# Bootloader also shows as UF2 USB drive. When the bootloader stops answering drive commands, kernel
	# usb-storage resets the whole USB device (every ~30s) and SAM-BA serial connection breaks: "No device found"
	if grep -qi "$WIO_VID:$WIO_PID_BOOT" <<<"$devs" && [[ -n $(storage_interfaces) ]]; then
		echo "Linux usb-storage driver uses Wio Terminal bootloader drive. Its USB resets break upload (bossac: No device found)."
		echo "Fix: make usb-storage ignore Wio Terminal bootloader ($WIO_VID:$WIO_PID_BOOT). Drag-and-drop UF2 drive is then not available"
		local ans=n
		[[ -t 0 ]] && read -r -p "Apply now with sudo (permanent: $STORAGECONF)? [y/N] " ans
		if [[ ${ans,,} == y* ]]; then
			echo "options usb-storage quirks=$STORAGEQUIRK" | sudo tee "$STORAGECONF" >/dev/null
			local q
			q=$(</sys/module/usb_storage/parameters/quirks)
			[[ ,$q, == *,$STORAGEQUIRK,* ]] || echo "${q:+$q,}$STORAGEQUIRK" | sudo tee /sys/module/usb_storage/parameters/quirks >/dev/null
			local i
			for i in $(storage_interfaces); do echo "$i" | sudo tee /sys/bus/usb/drivers/usb-storage/unbind >/dev/null; done
			echo "usb-storage now ignores Wio Terminal bootloader"
		else
			echo "  manual fix:" >&2
			echo "    echo 'options usb-storage quirks=$STORAGEQUIRK' | sudo tee $STORAGECONF" >&2
			echo "    echo '$STORAGEQUIRK' | sudo tee /sys/module/usb_storage/parameters/quirks" >&2
			echo "  then enter bootloader again (slide power switch down twice quickly)" >&2
			die "usb-storage would disturb upload"
		fi
	fi

	# In bootloader mode, check that SAM-BA bootloader answers its version command
	if grep -qi "$WIO_VID:$WIO_PID_BOOT" <<<"$devs" && command -v python3 >/dev/null; then
		local ver
		if ver=$(samba_version "$PORT"); then
			echo "bootloader: $ver"
		else
			die "bootloader on $PORT does not answer. Unplug USB cable, plug back, and slide power switch down twice quickly to enter bootloader again"
		fi
	fi
	echo "$PORT ok"
}

# Sends SAM-BA version command "V#" and prints answer. Fails if no answer in 2 seconds
samba_version() {
	python3 -I - "$1" <<'PYEOF'
import os, sys, termios, select, time
fd = os.open(sys.argv[1], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
a = termios.tcgetattr(fd)
a[0] = a[1] = a[3] = 0
a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
a[4] = a[5] = termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, a)
os.write(fd, b"N#V#")
out, end = b"", time.time() + 2
while time.time() < end and out.count(b"\n\r") < 2:  # Answers to N# and V#
    if select.select([fd], [], [], 0.1)[0]:
        out += os.read(fd, 256)
os.close(fd)
text = out.replace(b"\x00", b"").replace(b"\n\r", b" ").decode("ascii", "replace").strip()
print(text)
sys.exit(0 if text else 1)
PYEOF
}

# --- UF2 upload: bootloader USB drive ---
UF2FAMILY=0x55114460 # SAMD51
UF2BASE=0x4000       # Application start after bootloader

check_uf2() {
	local devs
	devs=$(wio_devices)
	echo "USB: ${devs:-no Seeed devices}"
	[[ -n $devs ]] || die "Wio Terminal not found on USB. Check power switch and that the cable carries data"
	command -v python3 >/dev/null || die "python3 needed for UF2 conversion"
	if grep -q "$STORAGEQUIRK" /sys/module/usb_storage/parameters/quirks "$STORAGECONF" 2>/dev/null; then
		die "usb-storage is set to ignore Wio Terminal bootloader, UF2 drive can not appear. Remove $STORAGECONF and
       run: echo '' | sudo tee /sys/module/usb_storage/parameters/quirks   (or reboot)"
	fi
}

# Prints block device of Wio Terminal bootloader drive, if present and not empty
uf2_drive() {
	local b
	for b in /sys/block/sd*; do
		[[ -e $b ]] || continue
		local props
		props=$(udevadm info -q property -p "$b" 2>/dev/null)
		grep -qi "^ID_VENDOR_ID=$WIO_VID" <<<"$props" && grep -qi "^ID_MODEL_ID=$WIO_PID_BOOT" <<<"$props" || continue
		[[ $(<"$b/size") -gt 0 ]] && echo "/dev/${b##*/}"
	done
	return 0
}

# Converts binary to UF2 (https://github.com/microsoft/uf2): 512 byte blocks with 256 bytes payload each
bin2uf2() {
	python3 -I - "$1" "$2" "$UF2BASE" "$UF2FAMILY" <<'PYEOF'
import struct, sys
data = open(sys.argv[1], "rb").read()
base, family = int(sys.argv[3], 0), int(sys.argv[4], 0)
chunks = [data[i:i + 256] for i in range(0, len(data), 256)]
with open(sys.argv[2], "wb") as f:
    for n, c in enumerate(chunks):
        hdr = struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0x2000, base + 256 * n, 256, n, len(chunks), family)
        f.write(hdr + c.ljust(476, b"\0") + struct.pack("<I", 0x0AB16F30))
PYEOF
}

# 1200 baud open and close makes running sketch reset to bootloader
touch1200() {
	python3 -I - "$1" <<'PYEOF'
import os, sys, termios, time
fd = os.open(sys.argv[1], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
a = termios.tcgetattr(fd)
a[2] |= termios.HUPCL
a[4] = a[5] = termios.B1200
termios.tcsetattr(fd, termios.TCSANOW, a)
time.sleep(0.1)
os.close(fd)
PYEOF
}

uf2_upload() {
	local uf2=$1 drive="" mnt i
	if [[ -n $PORT ]] && wio_devices | grep -qi "$WIO_VID:$WIO_PID_APP"; then
		echo "resetting sketch on $PORT to bootloader"
		touch1200 "$PORT" || true
	fi
	echo "waiting for Wio Terminal bootloader drive (slide power switch down twice quickly if blue LED does not pulse)"
	for ((i = 0; i < 120; i++)); do
		drive=$(uf2_drive | head -n 1)
		[[ -n $drive ]] && break
		sleep 0.5
	done
	[[ -n $drive ]] || die "bootloader drive did not appear in 60 s"
	sleep 1 # Let desktop automount act first
	mnt=$(findmnt -n -o TARGET --source "$drive" 2>/dev/null | head -n 1 || true)
	if [[ -z $mnt ]] && udisksctl mount --no-user-interaction -b "$drive" >/dev/null 2>&1; then
		mnt=$(findmnt -n -o TARGET --source "$drive" | head -n 1)
	fi
	if [[ -z $mnt ]]; then # udisks does not always register the bootloader drive, mount with sudo
		mnt=$TMP/uf2drive
		mkdir -p "$mnt"
		echo "udisks could not mount $drive, mounting with sudo"
		sudo mount -t vfat -o "uid=$(id -u),gid=$(id -g)" "$drive" "$mnt" || die "could not mount $drive. Mount it and copy $uf2 manually"
		SUDOMOUNT=$mnt
		trap 'sudo umount -l "$SUDOMOUNT" 2>/dev/null; mountpoint -q "$SUDOMOUNT" || rm -rf "$TMP"' EXIT
	fi
	[[ -f $mnt/INFO_UF2.TXT ]] || die "$mnt is not a UF2 bootloader drive (no INFO_UF2.TXT)"
	echo "$drive at $mnt: $(head -n 1 "$mnt/INFO_UF2.TXT" | tr -d '\r')"
	echo "copying $(stat -c %s "$uf2") bytes"
	# Bootloader writes flash while receiving and restarts after the last block, so the drive disappears.
	# Errors on sync after that are expected
	cp "$uf2" "$mnt/NEW.UF2" || die "copy failed"
	sync "$mnt/NEW.UF2" 2>/dev/null || true
	for ((i = 0; i < 40; i++)); do
		if ! wio_devices | grep -qi "$WIO_VID:$WIO_PID_BOOT"; then
			echo "bootloader restarted, sketch is running"
			return 0
		fi
		sleep 0.5
	done
	die "bootloader did not restart after copy. Upload probably failed (USB reset during copy?), see: journalctl -k --since -3min"
}

if [[ $UF2 == 1 ]]; then
	check_uf2
elif [[ -n $PORT ]]; then
	check_port
fi

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

# --- Unit tests of the game logic ---
if command -v cc >/dev/null; then
	make test BUILD="$TMP/test"
else
	echo "cc not found, skipping unit tests"
fi

# --- Toolchain ---
CORE=${FQBN%:*}
if ! arduino-cli core list --additional-urls "$SEEED_URL" | grep -q "^$CORE "; then
	echo "installing core $CORE"
	arduino-cli core update-index --additional-urls "$SEEED_URL"
	arduino-cli core install "$CORE" --additional-urls "$SEEED_URL"
fi

# --- Build ---
arduino-cli compile --fqbn "$FQBN" --additional-urls "$SEEED_URL" --output-dir "$TMP/build" . |
	grep -v "^Sketch uses\|^Global variables" || true
echo "$(stat -c %s "$TMP/build/wioworm.ino.bin") bytes"
if [[ $UF2 == 1 ]]; then
	bin2uf2 "$TMP/build/wioworm.ino.bin" "$TMP/wioworm.uf2"
	uf2_upload "$TMP/wioworm.uf2"
elif [[ -n $PORT ]]; then
	if ! arduino-cli upload --fqbn "$FQBN" --additional-urls "$SEEED_URL" -p "$PORT" --input-dir "$TMP/build" .; then
		echo "upload failed. Put Wio Terminal to bootloader mode (slide power switch down twice quickly, blue LED pulses)," >&2
		echo "check port with: ls /dev/ttyACM*  and run again" >&2
		exit 1
	fi
	echo "uploaded to $PORT"
fi
