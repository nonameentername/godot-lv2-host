extends SceneTree

const TEST_URI := "https://github.com/nonameentername/godot-lv2-host/simple_plugin"

var plugin: AudioPluginHostInstance
var passed: bool = false
var uri_configured: bool = false
var frames_waited: int = 0


func _resolve_test_bundle_dir() -> String:
	var env_dir := OS.get_environment("LV2_TEST_DIR")
	if not env_dir.is_empty():
		return env_dir

	var base_dir := ProjectSettings.globalize_path("res://")
	var candidates := [
		base_dir.path_join("build/linux/debug/tests"),
		base_dir.path_join("build/windows/debug/tests"),
		base_dir.path_join("build/macos/debug/tests"),
		base_dir.path_join("build/dev/tests"),
	]
	for path in candidates:
		if FileAccess.file_exists(path.path_join("simple_plugin.lv2/manifest.ttl")):
			return path
	return ""


func _init():
	var bundle_dir := _resolve_test_bundle_dir()
	if not bundle_dir.is_empty():
		ProjectSettings.set_setting("audio/audio-plugin-host/lv2_path", bundle_dir)

	var main_scene = preload("res://main.tscn")
	AudioPluginHostServer.layout_changed.connect(_on_layout_changed)
	AudioPluginHostServer.plugin_ready.connect(_on_ready)
	change_scene_to_packed(main_scene)


func _configure_test_plugin():
	if uri_configured:
		return
	uri_configured = true

	var backends := AudioPluginHostServer.get_backends()
	print("Backends: ", backends)
	assert(backends.has("lv2"), "Expected lv2 backend to be auto-discovered")
	assert(
		AudioPluginHostServer.get_backend_display_name("lv2") == "LV2", "Expected LV2 display name"
	)

	print("Testing LV2 plugin: ", TEST_URI)
	assert(
		AudioPluginHostServer.get_plugin_format(TEST_URI) == "lv2",
		"Expected lv2 format for test plugin"
	)
	assert(
		AudioPluginHostServer.get_plugin_name(TEST_URI) == "Simple LV2 Synth",
		"Expected Simple LV2 Synth name"
	)

	AudioPluginHostServer.set_uri(0, TEST_URI)


func _process(_delta: float) -> bool:
	frames_waited += 1

	if passed:
		return true

	if not uri_configured and AudioPluginHostServer.get_backends().size() > 0:
		_configure_test_plugin()

	if frames_waited > 120:
		push_error("Timed out waiting for plugin_ready")
		quit(1)
		return true

	return false


func _on_layout_changed():
	print("layout_changed")
	if not uri_configured and AudioPluginHostServer.get_backends().size() > 0:
		_configure_test_plugin()


func _on_ready(instance_name: String):
	if passed or instance_name != "Main":
		return
	print("plugin_ready: ", instance_name)

	plugin = AudioPluginHostServer.get_instance("Main")
	assert(plugin != null, "Expected Main instance")
	assert(plugin.get_format() == "lv2", "Expected lv2 format on instance")
	assert(plugin.get_output_channel_count() == 2, "Expected 2 output channels")
	assert(plugin.get_input_midi_count() == 1, "Expected 1 MIDI input")

	var in_params := plugin.get_input_parameters()
	print("Input params: ", in_params.size())
	assert(in_params.size() == 1, "Expected 1 input parameter (Gain)")
	var gain_param: AudioPluginHostParameter = in_params[0]
	assert(gain_param.symbol == "gain" and is_equal_approx(gain_param.default_value, 0.25))

	plugin.set_input_parameter(0, 0.5)
	assert(is_equal_approx(plugin.get_input_parameter(0), 0.5), "Expected updated gain 0.5")

	var presets := plugin.get_presets()
	print("Presets: ", presets)
	assert(presets.size() == 2, "Expected 2 presets")
	plugin.load_preset("Loud")
	assert(is_equal_approx(plugin.get_input_parameter(0), 0.75), "Expected Loud preset gain=0.75")

	var saved_state: PackedByteArray = plugin.get_state()
	assert(saved_state.size() > 0, "Expected non-empty LV2 plugin state")

	plugin.set_input_parameter(0, 0.1)
	assert(is_equal_approx(plugin.get_input_parameter(0), 0.1), "Expected gain 0.1 before restore")

	assert(plugin.set_state(saved_state), "Expected set_state() to succeed")
	assert(
		is_equal_approx(plugin.get_input_parameter(0), 0.75),
		"Expected restored gain 0.75 after set_state()"
	)

	assert(not plugin.has_ui(), "Simple LV2 test plugin should not report a GUI")

	plugin.note_on(0, 0, 64, 64)
	plugin.note_off(0, 0, 64)

	print("it works!")
	passed = true
	quit(0)
