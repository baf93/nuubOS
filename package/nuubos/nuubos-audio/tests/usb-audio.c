/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Exercise the actual daemon policy, registry callbacks and public snapshot. */
#define main audiod_main
#include "../src/audiod.c"
#undef main
#include <assert.h>

static void expect_output(const char *mode, struct audio_outputs outputs,
			  const char *expected)
{
	assert(strcmp(audio_select_output(mode, &outputs), expected) == 0);
}

static void test_policy(void)
{
	struct audio_outputs out = {0};
	expect_output("auto", out, "speaker");
	expect_output("usb", out, "speaker");
	out.hdmi = true;
	expect_output("auto", out, "hdmi");
	expect_output("usb", out, "hdmi");
	out.headphones = true;
	expect_output("auto", out, "headphones");
	out.usb = true;
	expect_output("auto", out, "usb");
	expect_output("bluetooth", out, "usb");
	out.bluetooth = true;
	expect_output("auto", out, "bluetooth");
	expect_output("usb", out, "usb");
	expect_output("analog", out, "headphones");
	expect_output("hdmi", out, "hdmi");
	expect_output("speaker", out, "speaker");
	out.headphones = false;
	expect_output("analog", out, "speaker");
	out.usb = false;
	expect_output("usb", out, "hdmi");
	out.usb = true;
	expect_output("usb", out, "usb");
	out.cast = true;
	const char *modes[] = { "auto", "usb", "analog", "bluetooth", "hdmi", "speaker" };
	for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++)
		expect_output(modes[i], out, "cast");
}

static void add_node(struct sink_watch *watch, uint32_t id,
		     const char *name, const char *media_class)
{
	const struct spa_dict_item items[] = {
		{ PW_KEY_NODE_NAME, name }, { PW_KEY_MEDIA_CLASS, media_class },
	};
	const struct spa_dict props = SPA_DICT_INIT_ARRAY(items);
	sink_watch_global(watch, id, 0, PW_TYPE_INTERFACE_Node, 0, &props);
}

static void test_hotplug(void)
{
	struct audio_state state = {0};
	struct sink_watch watch = { .state = &state };
	add_node(&watch, 10, "nuubos_analog", "Audio/Sink");
	/* A capture-only microphone must not steal playback. */
	add_node(&watch, 20, "alsa_input.usb-Microphone-00.mono-fallback", "Audio/Source");
	sink_watch_usb_availability(&watch, &state);
	assert(!state.usb_available && state.usb_microphone_available);
	add_node(&watch, 30, "alsa_output.usb-Headset-00.analog-stereo", "Audio/Sink");
	add_node(&watch, 31, "alsa_input.usb-Headset-00.mono-fallback", "Audio/Source");
	add_node(&watch, 40, "alsa_output.usb-DAC-00.analog-stereo", "Audio/Sink");
	/* A sink monitor is not a microphone. */
	add_node(&watch, 41, "alsa_output.usb-DAC-00.monitor", "Audio/Source");
	sink_watch_usb_availability(&watch, &state);
	assert(state.usb_available && state.usb_microphone_available);
	strcpy(state.selected, "usb");
	strcpy(state.applied_route, "usb");
	strcpy(state.sink_id, "40");
	sink_watch_global_remove(&watch, 40);
	assert(state.applied_route[0] == '\0' && state.sink_id[0] == '\0');
	sink_watch_usb_availability(&watch, &state);
	assert(state.usb_available); /* The other headset is still connected. */
	sink_watch_global_remove(&watch, 30);
	sink_watch_usb_availability(&watch, &state);
	assert(!state.usb_available && state.usb_microphone_available);
	sink_watch_global_remove(&watch, 20);
	sink_watch_global_remove(&watch, 31);
	sink_watch_global_remove(&watch, 999);
	sink_watch_usb_availability(&watch, &state);
	assert(!state.usb_available && !state.usb_microphone_available);
	add_node(&watch, 50, "alsa_output.usb-Headset-00.analog-stereo", "Audio/Sink");
	sink_watch_usb_availability(&watch, &state);
	assert(state.usb_available);
	add_node(&watch, 60, "nuubos_cast", "Audio/Sink");
	assert(watch.cast_id == 60 && watch.cast_changed);
	sink_watch_global_remove(&watch, 60);
	assert(watch.cast_id == 0);
	sink_watch_close(&watch);
	assert(watch.nodes == NULL);
}

static void test_volume_and_contract(void)
{
	struct audio_state state = {0};
	char reply[2048];
	load_config(&state);
	assert(state.volume_usb == 50 && valid_output("usb") && volume_supported("usb"));
	assert(!volume_supported("hdmi"));
	set_volume_memory(&state, "usb", 23);
	strcpy(state.selected, "usb");
	strcpy(state.sink_id, "30");
	assert(selected_volume(&state) == 23);
	assert(apply_selected_master_volume(&state) == 0);
	assert(toggle_selected_mute(&state, NULL) == 0);
	assert(state.volume_usb == 0 && state.unmute_usb == 23);
	assert(toggle_selected_mute(&state, NULL) == 0);
	assert(state.volume_usb == 23 && state.volume_bluetooth == 50);
	assert(flush_volume_config(&state) == 0);
	assert(update_config("AUDIO_OUTPUT", "USB") == 0);
	struct audio_state restored = {0};
	load_config(&restored);
	assert(strcmp(restored.mode, "usb") == 0 && restored.volume_usb == 23);
	state.usb_available = true;
	state.usb_microphone_available = true;
	status_reply(&state, reply, sizeof(reply));
	assert(strstr(reply, "available.usb=1\n"));
	assert(strstr(reply, "capture.available.usb=1\n"));
	assert(strstr(reply, "volume.usb=23\n"));
	route_reply(&state, reply, sizeof(reply));
	assert(strcmp(reply, "default\n") == 0);
	state.usb_available = false;
	route_reply(&state, reply, sizeof(reply));
	assert(strcmp(reply, "unavailable\n") == 0);
	for (int version = 1; version <= 2; version++) {
		DBusMessage *message = dbus_message_new_signal(AUDIO_OBJECT_PATH,
			AUDIO_INTERFACE, version == 1 ? "StateChanged" : "StateChanged2");
		assert(message != NULL);
		append_state_args(message, &state, version == 2);
		assert(strcmp(dbus_message_get_signature(message),
			version == 1 ? "ssibbbbbiib" : "ssibbbbbiibbb") == 0);
		dbus_message_unref(message);
	}
}

static long helper_log_size(void)
{
	FILE *fp = fopen(getenv("PW_LOG"), "r");
	assert(fp != NULL);
	assert(fseek(fp, 0, SEEK_END) == 0);
	long size = ftell(fp);
	fclose(fp);
	return size;
}

static void test_registry_routing(void)
{
	struct audio_state state = {0};
	struct sink_watch watch = { .state = &state };
	load_config(&state);
	strcpy(state.mode, "auto");
	const char *analog = "\"10\":{\"node.name\":\"nuubos_analog\",\"media.class\":\"Audio/Sink\"}";
	char fixture[512];
	snprintf(fixture, sizeof(fixture), "{%s,"
		"\"30\":{\"node.name\":\"alsa_output.usb-Headset\",\"media.class\":\"Audio/Sink\"},"
		"\"40\":{\"node.name\":\"alsa_output.usb-DAC\",\"media.class\":\"Audio/Sink\"}}", analog);
	assert(setenv("PW_FIXTURE", fixture, 1) == 0);
	add_node(&watch, 10, "nuubos_analog", "Audio/Sink");
	add_node(&watch, 30, "alsa_output.usb-Headset", "Audio/Sink");
	add_node(&watch, 40, "alsa_output.usb-DAC", "Audio/Sink");
	sink_watch_reconcile(&watch, NULL);
	assert(strcmp(state.selected, "usb") == 0 && strcmp(state.sink_id, "30") == 0);
	long size = helper_log_size();
	add_node(&watch, 31, "alsa_input.usb-Headset", "Audio/Source");
	sink_watch_reconcile(&watch, NULL);
	assert(state.usb_microphone_available);
	assert(helper_log_size() == size); /* Capture must not reset playback gain. */
	sink_watch_global_remove(&watch, 31);
	sink_watch_reconcile(&watch, NULL);
	assert(!state.usb_microphone_available && helper_log_size() == size);

	snprintf(fixture, sizeof(fixture), "{%s,"
		"\"40\":{\"node.name\":\"alsa_output.usb-DAC\",\"media.class\":\"Audio/Sink\"}}", analog);
	assert(setenv("PW_FIXTURE", fixture, 1) == 0);
	sink_watch_global_remove(&watch, 30);
	sink_watch_reconcile(&watch, NULL);
	assert(strcmp(state.applied_route, "usb") == 0 && strcmp(state.sink_id, "40") == 0);
	assert(helper_log_size() > size);

	strcpy(state.mode, "usb");
	snprintf(fixture, sizeof(fixture), "{%s}", analog);
	assert(setenv("PW_FIXTURE", fixture, 1) == 0);
	sink_watch_global_remove(&watch, 40);
	sink_watch_reconcile(&watch, NULL);
	assert(strcmp(state.selected, "speaker") == 0 && strcmp(state.mode, "usb") == 0);
	snprintf(fixture, sizeof(fixture), "{%s,"
		"\"50\":{\"node.name\":\"alsa_output.usb-Headset\",\"media.class\":\"Audio/Sink\"}}", analog);
	assert(setenv("PW_FIXTURE", fixture, 1) == 0);
	add_node(&watch, 50, "alsa_output.usb-Headset", "Audio/Sink");
	sink_watch_reconcile(&watch, NULL);
	assert(strcmp(state.selected, "usb") == 0 && strcmp(state.sink_id, "50") == 0);
	sink_watch_close(&watch);
}

/* A failing route apply (PipeWire still starting at boot) is retried once
 * per ROUTE_RETRY_MS by the main loop timer, not on every event: the
 * events must not keep the loop (and STATUS) busy. */
static void test_route_retry(void)
{
	struct audio_state state = {0};
	load_config(&state);
	strcpy(state.mode, "auto");
	state.hdmi_known = true;
	state.hdmi_available = true;
	assert(setenv("PW_FIXTURE", "{\"20\":{\"node.name\":\"nuubos_hdmi\",\"media.class\":\"Audio/Sink\"}}", 1) == 0);
	assert(setenv("PW_FAIL_DEFAULT", "1", 1) == 0);
	long size = helper_log_size();
	reconcile_selection(&state);
	long after_first = helper_log_size();
	assert(after_first > size && state.route_retry && state.applied_route[0] == '\0');
	for (int i = 0; i < 5; i++)
		reconcile_selection(&state);
	assert(helper_log_size() == after_first); /* no new try before the timer */
	int timeout = main_loop_timeout_ms(&state);
	assert(timeout >= 0 && timeout <= (int)ROUTE_RETRY_MS);
	assert(unsetenv("PW_FAIL_DEFAULT") == 0);
	state.route_retry_due = 0; /* the timer fired */
	reconcile_selection(&state);
	assert(!state.route_retry && strcmp(state.applied_route, "hdmi") == 0);
	/* Only the playback watch's timer is left. */
	state.pcm_watch_due = monotonic_ms() + PCM_WATCH_MS;
	assert(main_loop_timeout_ms(&state) > (int)ROUTE_RETRY_MS);
}

static void write_pcm(int card, const char *state, unsigned long long hw_ptr)
{
	char path[512];
	FILE *fp;

	snprintf(path, sizeof(path), ASOUND_DIR "/card%d/pcm0p/sub0/status", card);
	assert((fp = fopen(path, "w")) != NULL);
	if (strcmp(state, "closed") == 0)
		fputs("closed\n", fp);
	else
		fprintf(fp, "state: %s\nowner_pid   : 987\ntrigger_time: 1.0\ntstamp      : 0.0\ndelay       : 1024\navail       : 0\navail_max   : 1024\n-----\nhw_ptr      : %llu\nappl_ptr    : %llu\n",
			state, hw_ptr, hw_ptr + 1024);
	fclose(fp);
}

static void write_id(int card, const char *id)
{
	char path[512];
	FILE *fp;

	snprintf(path, sizeof(path), ASOUND_DIR "/card%d/id", card);
	assert((fp = fopen(path, "w")) != NULL);
	fprintf(fp, "%s\n", id);
	fclose(fp);
}

static int recover_calls(void)
{
	FILE *fp = fopen(getenv("PW_CLI_LOG"), "r");
	char line[128];
	int n = 0;

	if (!fp)
		return 0;
	while (fgets(line, sizeof(line), fp))
		n += strstr(line, "send-command") != NULL;
	fclose(fp);
	return n;
}

/* A RUNNING PCM whose pointer stops is recovered once (then not again
 * within PCM_RECOVER_GAP_MS); moving, paused or closed ones never; a sleep
 * forgets the pointers from before it. */
static int wait_recover(int want)
{
	for (int i = 0; i < 100 && recover_calls() < want; i++)
		usleep(20000);
	return recover_calls();
}

static void test_pcm_watch(void)
{
	struct audio_state state = {0};

	assert(setenv("PW_FIXTURE", "{\"30\":{\"node.name\":\"nuubos_analog\",\"media.class\":\"Audio/Sink\",\"api.alsa.path\":\"hw:Codec,0\"},"
			  "\"46\":{\"node.name\":\"alsa_output.platform-sound_hdmi\",\"media.class\":\"Audio/Sink\",\"api.alsa.path\":\"hw:1\"}}", 1) == 0);
	write_pcm(0, "RUNNING", 1000);
	write_pcm(1, "closed", 0);
	watch_pcms(&state);
	write_pcm(0, "RUNNING", 89000);
	state.pcm_watch_due = 0;
	watch_pcms(&state);
	assert(recover_calls() == 0);                 /* moving */
	state.pcm_watch_due = 0;
	watch_pcms(&state);
	assert(wait_recover(1) == 1);                 /* stopped: card 0 = Codec = node 30 only */
	state.pcm_watch_due = 0;
	watch_pcms(&state);
	usleep(300000);
	assert(recover_calls() == 1);                 /* not again inside the gap */
	write_pcm(0, "PAUSED", 89000);
	state.pcm_watch_due = 0;
	watch_pcms(&state);
	state.pcm_watch_due = 0;
	watch_pcms(&state);
	write_pcm(0, "RUNNING", 89000);
	forget_pcm_pointers(&state);                  /* LIFECYCLE RESUME */
	state.pcm_watch_due = 0;
	watch_pcms(&state);
	usleep(300000);
	assert(recover_calls() == 1);                 /* paused, then a sleep: never */
	/* HyperSleep: only the HDMI's, only an open one; stuck in XRUN counts. */
	write_id(0, "Codec");
	write_id(1, "HDMI");
	reopen_hdmi_pcms();
	usleep(300000);
	assert(recover_calls() == 1);
	write_pcm(1, "SUSPENDED", 1024);
	reopen_hdmi_pcms();
	assert(wait_recover(2) == 2);
	write_pcm(0, "closed", 0);
	write_pcm(1, "XRUN", 1024);
	forget_pcm_pointers(&state);
	state.pcm_watch_due = 0;
	watch_pcms(&state);
	state.pcm_watch_due = 0;
	watch_pcms(&state);
	assert(wait_recover(3) == 3);
	FILE *fp = fopen(getenv("PW_CLI_LOG"), "r");
	char line[128] = "";
	assert(fp && fgets(line, sizeof(line), fp));
	fclose(fp);
	assert(strcmp(line, "send-command 30 Suspend {}\n") == 0);
}

/* After a start the amplifier waits for the codec: open, and settled. */
static void test_quiet_start(void)
{
	struct audio_state state = { .system_ctl_fd = -1 };

	write_id(0, "Codec");
	assert(!quiet_start(&state));
	state.quiet_until = monotonic_ms() + 60000;
	state.quiet_prime_at = state.quiet_until; /* no player here */
	write_pcm(0, "closed", 0);
	assert(quiet_start(&state) && !state.quiet_open_since);
	assert(main_loop_timeout_ms(&state) <= 250);
	write_pcm(0, "SETUP", 0); /* open, but standing still: it would pop */
	assert(quiet_start(&state) && !state.quiet_open_since);
	write_pcm(0, "RUNNING", 0);
	assert(quiet_start(&state) && state.quiet_open_since);
	speaker_park(&state, false); /* a cue meanwhile does not bring it on */
	assert(quiet_start(&state));
	write_pcm(0, "closed", 0); /* WirePlumber's own look: starts again */
	assert(quiet_start(&state) && !state.quiet_open_since);
	write_pcm(0, "RUNNING", 1);
	assert(quiet_start(&state));
	state.quiet_open_since -= QUIET_SETTLE_MS;
	assert(!quiet_start(&state) && !quiet_start(&state));
	/* The silence goes on past the amplifier; its player ends later. */
	assert(state.quiet_stop_at > monotonic_ms() && main_loop_timeout_ms(&state) <= 250);
	state.quiet_stop_at = 1;
	assert(!quiet_start(&state) && !state.quiet_stop_at);
	state.quiet_until = 1; /* its time has passed */
	assert(!quiet_start(&state));

	/* The same after a sleep. */
	begin_quiet_start(&state);
	assert(state.quiet_until > monotonic_ms() && !state.quiet_open_since && !state.quiet_prime_at);
	speaker_park(&state, false);
	assert(quiet_start(&state));
}

int main(void)
{
	test_policy();
	test_hotplug();
	test_volume_and_contract();
	test_registry_routing();
	test_route_retry();
	test_pcm_watch();
	test_quiet_start();
	puts("[PASS] audio policy, USB registry hotplug, volume persistence/mute, D-Bus compatibility, route retry timer, playback stall watch");
	return 0;
}
