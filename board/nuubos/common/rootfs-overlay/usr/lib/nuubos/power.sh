#!/bin/sh

POWER_CONFIG=/state/config/nuubos.conf

CPU_POLICY=/sys/devices/system/cpu/cpufreq/policy0
for GPU_DEVFREQ in /sys/class/devfreq/*.gpu; do break; done
# The clocks of this console's SoC (AUTO_CPU_MAX, ...).
. /usr/lib/nuubos/platform.conf

# Written by nuubos-emud while a game runs (docs/dev/perf-power.md 3.1).
GAME_CPU_MAX_FILE=/run/nuubos/game-cpu-max

power_log()
{
	echo "nuubOS power: $*"
}

find_cpu_thermal_zone()
{
	for zone in /sys/class/thermal/thermal_zone*; do
		[ -r "$zone/type" ] || continue

		# H700 cpu-thermal, SSD202D cpu0-thermal.
		case "$(cat "$zone/type")" in
			cpu-thermal|cpu0-thermal)
				echo "$zone"
				return 0
				;;
		esac
	done

	return 1
}

apply_thermal_policy()
{
	# No tuning in platform.conf: the kernel's own governor stays.
	[ -n "$THERMAL_K_PO" ] || return 0

	TZ="$(find_cpu_thermal_zone)" || {
		power_log "cpu-thermal zone not found" >&2
		return 1
	}

	[ -w "$TZ/policy" ] || {
		power_log "thermal policy is not writable" >&2
		return 1
	}

	#
	# Switching governor initializes the kernel default PID values.
	# Do it only when necessary, then apply the tuning of platform.conf.
	#
	if [ "$(cat "$TZ/policy")" != "power_allocator" ]; then
		echo power_allocator > "$TZ/policy" || return 1
	fi

	echo "$THERMAL_K_PO" > "$TZ/k_po" || return 1
	echo "$THERMAL_K_PU" > "$TZ/k_pu" || return 1
	echo 0  > "$TZ/k_i" || return 1
	echo 0  > "$TZ/k_d" || return 1
	echo 0  > "$TZ/integral_cutoff" || return 1

	return 0
}

apply_limits()
{
	MODE="$1"

	[ -w "$CPU_POLICY/scaling_max_freq" ] || {
		power_log "CPU cpufreq policy unavailable" >&2
		return 1
	}

	# AUTO_GPU_MAX=0: a console without a GPU.
	[ "$AUTO_GPU_MAX" = 0 ] || [ -w "$GPU_DEVFREQ/max_freq" ] || {
		power_log "GPU devfreq unavailable" >&2
		return 1
	}

	case "$MODE" in
		AUTO)
			CPU_MAX="$AUTO_CPU_MAX"
			GPU_MAX="$AUTO_GPU_MAX"
			;;
		BATTERY_SAVER)
			CPU_MAX="$BATTERY_SAVER_CPU_MAX"
			GPU_MAX="$BATTERY_SAVER_GPU_MAX"
			;;
		*)
			power_log "invalid mode: $MODE" >&2
			return 1
			;;
	esac

	if [ -e /run/nuubos/screen-off ] && [ "$CPU_MAX" -gt "$SCREEN_OFF_CPU_MAX" ]; then
		CPU_MAX="$SCREEN_OFF_CPU_MAX"
	fi

	# A running game that keeps its frame rate with less (nuubos-emud,
	# frame-rate aware limit; the file is gone when no game runs).
	GAME_CPU_MAX="$(cat "$GAME_CPU_MAX_FILE" 2>/dev/null)"
	CPU_MIN="$(cat "$CPU_POLICY/cpuinfo_min_freq")"
	case "$GAME_CPU_MAX" in
		# A game whose frames come late when the clock goes down between them.
		hold) [ -e /run/nuubos/screen-off ] || CPU_MIN="$CPU_MAX" ;;
		''|*[!0-9]*) ;;
		*)
			if [ "$GAME_CPU_MAX" -gt 0 ] && [ "$CPU_MAX" -gt "$GAME_CPU_MAX" ]; then
				CPU_MAX="$GAME_CPU_MAX"
			fi
			;;
	esac

	echo "$CPU_MAX" > "$CPU_POLICY/scaling_max_freq" || return 1
	echo "$CPU_MIN" > "$CPU_POLICY/scaling_min_freq" || return 1
	[ "$AUTO_GPU_MAX" = 0 ] || echo "$GPU_MAX" > "$GPU_DEVFREQ/max_freq" || return 1

	return 0
}

apply_power_mode()
{
	MODE="$1"

	apply_thermal_policy || return 1
	apply_limits "$MODE" || return 1

	# Runtime mark for the services that save power too (lightingd: dimmer,
	# slower RGB; audiod: analog path suspended when idle).
	mkdir -p /run/nuubos
	if [ "$MODE" = BATTERY_SAVER ]; then
		: > /run/nuubos/battery-saver
	else
		rm -f /run/nuubos/battery-saver
	fi

	power_log "mode applied: $MODE"
	return 0
}

read_power_mode()
{
	SYSTEM_CONFIG=/state/config/nuubos-system.conf

	if [ -f "$SYSTEM_CONFIG" ]; then
		PROFILE="$(sed -n 's/^PERFORMANCE_PROFILE=//p' "$SYSTEM_CONFIG" | head -n 1)"
		case "$PROFILE" in
			auto) echo AUTO; return 0 ;;
			battery-saver) echo BATTERY_SAVER; return 0 ;;
		esac
	fi

	if [ ! -f "$POWER_CONFIG" ]; then
		echo AUTO
		return 0
	fi

	MODE="$(sed -n 's/^POWER_MODE=//p' "$POWER_CONFIG" | head -n 1)"

	case "$MODE" in
		AUTO|BATTERY_SAVER)
			echo "$MODE"
			;;
		*)
			power_log "invalid or missing saved mode, using AUTO" >&2
			echo AUTO
			;;
	esac
}

# One writer of nuubos.conf at a time (audiod, displayctl, usersd take the same
# lock).
save_power_mode()
{
	(flock 8; write_power_mode "$1") 8<"${POWER_CONFIG%/*}"
}

write_power_mode()
{
	MODE="$1"

	[ -f "$POWER_CONFIG" ] || {
		power_log "persistent config unavailable: $POWER_CONFIG" >&2
		return 1
	}

	TMP="${POWER_CONFIG}.tmp.$$"

	awk -v mode="$MODE" '
		BEGIN {
			found = 0
		}

		/^POWER_MODE=/ {
			print "POWER_MODE=" mode
			found = 1
			next
		}

		{
			print
		}

		END {
			if (!found)
				print "POWER_MODE=" mode
		}
	' "$POWER_CONFIG" > "$TMP" || {
		rm -f "$TMP"
		return 1
	}

	chmod 600 "$TMP" || {
		rm -f "$TMP"
		return 1
	}

	mv "$TMP" "$POWER_CONFIG" || {
		rm -f "$TMP"
		return 1
	}

	return 0
}
