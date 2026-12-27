extends RefCounted



const ACTIONS: = {
	"steer_port": ["Steer to port", [KEY_A, KEY_LEFT], []], 
	"steer_stbd": ["Steer to starboard", [KEY_D, KEY_RIGHT], []], 
	"fine": ["Fine steering (hold)", [KEY_SHIFT], []], 
	"tack": ["Tack or gybe (assisted)", [KEY_SPACE], [JOY_BUTTON_A]], 
	"sheet_in": ["Mainsheet in", [KEY_W, KEY_UP], []], 
	"sheet_out": ["Mainsheet out", [KEY_S, KEY_DOWN], []], 
	"jib_in": ["Jib sheet in", [KEY_Q], []], 
	"jib_out": ["Jib sheet out", [KEY_E], []], 
	"autotrim": ["Auto-trim on / off", [KEY_T], []], 
	"hike_out": ["Hike out / right a capsize", [KEY_R], [JOY_BUTTON_RIGHT_SHOULDER]], 
	"hike_in": ["Hike in", [KEY_F], [JOY_BUTTON_LEFT_SHOULDER]], 
	"kite": ["Hoist / drop spinnaker", [KEY_K], [JOY_BUTTON_B]], 
	"autopilot": ["Autopilot", [KEY_O], [JOY_BUTTON_X]], 
	"coach": ["Coach hints on / off", [KEY_J], []], 
	"camera": ["Camera: chase / helm / overhead", [KEY_C], [JOY_BUTTON_Y]], 
	"cam_chase": ["Camera: chase", [KEY_1], []], 
	"cam_helm": ["Camera: helm", [KEY_2], []], 
	"cam_top": ["Camera: overhead", [KEY_3], []], 
	"chart": ["Chart large / small", [KEY_M], [JOY_BUTTON_LEFT_STICK]], 
	"chart_follow": ["Chart: follow the boat", [KEY_H], []], 
	"laylines": ["Laylines", [KEY_L], []], 
	"gust_view": ["Gust view", [KEY_G], []], 
	"warp_down": ["Time warp slower", [KEY_BRACKETLEFT], []], 
	"warp_up": ["Time warp faster", [KEY_BRACKETRIGHT], []], 
	"pause": ["Pause", [KEY_P, KEY_ESCAPE], [JOY_BUTTON_START]], 
	"ctl_prev": ["Sail control: previous", [KEY_Z], []], 
	"ctl_next": ["Sail control: next", [KEY_X], []], 
	"ctl_ease": ["Ease the sail control", [KEY_COMMA], []], 
	"ctl_pull": ["Pull the sail control", [KEY_PERIOD], []], 
	"ctl_reset": ["Sail controls back to the assist", [KEY_N], []], 
	"protest": ["Protest", [KEY_Y], []], 
	"penalty": ["Take a penalty", [KEY_V], []], 
	"perf": ["Performance overlay", [KEY_F3], []], 
	"fullscreen": ["Full screen", [KEY_F11], []], 
	"help": ["Controls page", [KEY_F1], []], 
}

static func apply(saved: Dictionary) -> void :
	_hints = ""
	for a in ACTIONS:
		if InputMap.has_action(a): InputMap.erase_action(a)
		InputMap.add_action(a, 0.3)
		var keys: Array = saved.get(a, ACTIONS[a][1])
		for k in keys:
			var ev: = InputEventKey.new();ev.physical_keycode = int(k);InputMap.action_add_event(a, ev)
		for b in ACTIONS[a][2]:
			var jb: = InputEventJoypadButton.new();jb.button_index = int(b);InputMap.action_add_event(a, jb)

# The name on the key cap, not the engine's name for it ("]" rather than "BracketRight").
const KEY_LABELS: = {KEY_BRACKETLEFT: "[", KEY_BRACKETRIGHT: "]", KEY_COMMA: ",", KEY_PERIOD: ".", KEY_SLASH: "/", KEY_BACKSLASH: "\\", KEY_SEMICOLON: ";", KEY_APOSTROPHE: "'", KEY_MINUS: "-", KEY_EQUAL: "=", KEY_QUOTELEFT: "`", KEY_ESCAPE: "Esc", KEY_PAGEUP: "PgUp", KEY_PAGEDOWN: "PgDn"}
static func key_label(code: int) -> String:
	return KEY_LABELS[code] if KEY_LABELS.has(code) else OS.get_keycode_string(code)

static func first_key(a: String) -> String:   # the first key bound to an action ("" if none)
	for ev in InputMap.action_get_events(a):
		if ev is InputEventKey: return key_label(ev.physical_keycode)
	return ""

# The line of key hints along the bottom of the race screen, from the bindings as they are now.
static var _hints: = ""
static func hint_line() -> String:
	if _hints == "":
		var parts: PackedStringArray = []
		for q in [["steer_port", "steer_stbd", "steer"], ["sheet_in", "sheet_out", "main"], ["tack", "", "tack/gybe"], ["protest", "", "protest"], ["penalty", "", "penalty"], ["camera", "", "camera"], ["chart", "", "chart"], ["autopilot", "", "autopilot"], ["coach", "", "coach"], ["warp_down", "warp_up", "warp"]]:
			var k1: = first_key(q[0]); var k2: = first_key(q[1]) if q[1] != "" else ""
			if k1 == "" and k2 == "": continue
			var sep: = " " if (k1.length() == 1 and k2.length() == 1 and not (k1 + k2).is_valid_identifier()) else "/"
			parts.append((k1 + (sep + k2 if k2 != "" else "")) + " " + q[2])
		var pk: = ""
		for ev in InputMap.action_get_events("pause"):
			if ev is InputEventKey and ev.physical_keycode == KEY_ESCAPE: pk = "Esc"
		if pk == "": pk = first_key("pause")
		if pk != "": parts.append(pk + " pause")
		_hints = "  -  ".join(parts)
	return _hints

static func keys_text(a: String) -> String:
	var out: PackedStringArray = []
	for ev in InputMap.action_get_events(a):
		if ev is InputEventKey: out.append(key_label(ev.physical_keycode))
	return "  /  ".join(out)

static func keys_of(a: String) -> Array:
	var out: = []
	for ev in InputMap.action_get_events(a):
		if ev is InputEventKey: out.append(int(ev.physical_keycode))
	return out
