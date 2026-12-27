extends Node3D








const T: = preload("res://ui/theme.gd")
const Controls: = preload("res://ui/controls.gd")
const Menu: = preload("res://ui/menu.gd")
const Hud: = preload("res://ui/hud.gd")
const Chart: = preload("res://ui/chart.gd")
const Overlays: = preload("res://ui/overlays.gd")
const School: = preload("res://ui/school.gd")
const Tactics: = preload("res://ui/tactics.gd")
const PerfOverlay: = preload("res://ui/perf.gd")
const Sound: = preload("res://audio/sound.gd")
const View: = preload("res://view.gd")

const VERSION: = "2.0.0-alpha"
enum St{BOOT, MENU, LOADING, PLAY, PAUSED, RESULTS, ERROR}
var st: = St.BOOT
var help_open: = false
var game: Object
var sim: Object
var data_dir: = ""
var boot_step: = 0
var loading_frames: = 0
var restart: = false
const SETTINGS_REV: = 3
var settings: = {"rev": SETTINGS_REV, "preset": 2, "shadows": 2, "ssr": true, "ssao": true, "volumetrics": false, "msaa": 1, "scale": 1.0, "trees": 1.0, "distance": 1.0, 
	"fullscreen": false, "vsync": true, "ui_scale": 1.0, "vol_master": 0.8, "vol_ambient": 0.8, "vol_effects": 0.9, "key_hints": true, "keys": {}, "view2d": false}

var ui: CanvasLayer
var backdrop: TextureRect
var menu: Control
var hud: Control
var chart: Control
var overlays: Control
var perf: Control
var sound: Node
var view: Node3D
var bview: Node3D
var bsim: Object
var b_wait: = -1.0
var b_swap: = false
var b_angle: = 0.6
var b_key: = ""
var perf_t: = 0.0
var cam: Camera3D

enum Cam{CHASE, HELM, TOP}
var cam_mode: int = Cam.CHASE
var cam_yaw: = 0.0
var cam_pitch: = 0.25
var cam_dist: = 1.0
var look_yaw: = 0.0
var look_pitch: = -0.05
var cam_init: = false
var cam_s: = Vector3.ZERO
var show_lay: = true
var gust_view: = false
var big_map: = false
var reviewing: = false
var hud_drag: = {}
var school: Control
var tactics: Control
var tac_on: = false          # this race is shown in the top-down tactics view (the 3D world is not built until asked for)
var school_lesson: = ""   # the lesson a drill was started from: the school reopens there afterwards
var review_vis: = true
var view_drag: = false
var finish_wall: = -1.0
var results_shown: = false
var wall: = 0.0
var hud_data: = {}

var aq_drop: = 0
var aq_slow: = 0.0
var aq_fast: = 0.0
var aq_hold: = 0.0




var opt: = {"shot": "", "screen": "", "tab": "", "frames": 40, "warm": 0.0, "set": "", "cam": "", "gfx": -1, "hud": "", "wx": "", "kite": "", "backdrop": "", "view": "", "orbit": "", "perf": "", "run": 0.0, "gust": "", "tcam": "", "pick": "", "find": "", "rvt": -1e9, "click": "", "lesson": "", "answer": -1, "v2d": "", "tilt": "", "twa": 0.0}
var frame: = 0
var _dev_hdg: = 0.0

func _ready() -> void :
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--") and a.contains("="):
			var kv: = a.substr(2).split("=", true, 1)
			if opt.has(kv[0]):
				var cur = opt[kv[0]]
				opt[kv[0]] = float(kv[1]) if cur is float else (int(kv[1]) if cur is int else kv[1])
	process_mode = Node.PROCESS_MODE_ALWAYS
	data_dir = OS.get_environment("LFX_DATA")
	if data_dir == "": data_dir = OS.get_executable_path().get_base_dir().path_join("data")
	T.load_fonts(data_dir)
	cam = Camera3D.new();cam.near = 0.2;cam.far = 90000.0;cam.fov = 55.0;add_child(cam);cam.make_current()
	ui = CanvasLayer.new();add_child(ui)
	var root: = Control.new();root.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);root.theme = T.make();root.mouse_filter = Control.MOUSE_FILTER_IGNORE;ui.add_child(root)
	backdrop = TextureRect.new();backdrop.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);backdrop.stretch_mode = TextureRect.STRETCH_SCALE;backdrop.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var gr: = Gradient.new();gr.offsets = PackedFloat32Array([0.0, 0.52, 0.56, 1.0]);gr.colors = PackedColorArray([Color("6fa5d6"), Color("cfe0ea"), Color("3f6f8f"), Color("12344c")])
	var gt: = GradientTexture2D.new();gt.gradient = gr;gt.fill_from = Vector2(0, 0);gt.fill_to = Vector2(0, 1);gt.width = 8;gt.height = 256;backdrop.texture = gt;root.add_child(backdrop)
	tactics = Tactics.new();root.add_child(tactics)
	hud = Hud.new();hud.visible = false;root.add_child(hud)
	chart = Chart.new();chart.visible = false;chart.enlarge_requested.connect( func(): _set_big_map(true));chart.review_closed.connect( func(): _review(false));root.add_child(chart)
	overlays = Overlays.new();root.add_child(overlays);overlays.action.connect(_overlay_action);overlays.bindings_changed.connect(_save_settings)
	school = School.new();root.add_child(school)
	school.start_drill.connect(_school_drill);school.progress_changed.connect( func(): settings["school"] = school.progress;_save_settings())
	school.closed.connect( func(): menu.go_btn.grab_focus.call_deferred())
	perf = PerfOverlay.new();root.add_child(perf)
	sound = Sound.new();add_child(sound)
	Controls.apply({})
	overlays.show_boot("Loading charts...")
	get_window().size_changed.connect(_layout)

func _fatal(msg: String) -> void :
	push_error(msg);print("FATAL: ", msg)
	st = St.ERROR;overlays.show_boot(msg, true)
	if opt.shot != "" or DisplayServer.get_name() == "headless": get_tree().quit(1)

func _boot() -> void :
	if not ClassDB.class_exists("LfxGame") or not ClassDB.class_exists("LfxSim"):
		_fatal("The simulation library did not load. Keep liblfx.windows.x86_64.dll next to LakeEffectRegatta.exe (Linux: liblfx.linux.x86_64.so).");return
	if not FileAccess.file_exists(data_dir.path_join("world.json")):
		_fatal("The game data was not found in\n%s\nKeep the data folder next to the game." % data_dir);return
	game = ClassDB.instantiate("LfxGame")
	var r: Dictionary = game.boot(data_dir + "/")
	if not r.ok: _fatal(String(r.msg));return
	var js = JSON.parse_string(game.get_extra())
	if js is Dictionary:
		for k in js: settings[k] = js[k]
		if settings.get("school") is Dictionary: school.progress = settings.school
		if int(js.get("rev", 0)) < SETTINGS_REV:
			settings["rev"] = SETTINGS_REV
			if Menu.PRESETS.has(int(settings.preset)):
				for k in Menu.PRESETS[int(settings.preset)]: settings[k] = Menu.PRESETS[int(settings.preset)][k]
	if int(opt.gfx) >= 0:
		settings["preset"] = int(opt.gfx)
		for k in Menu.PRESETS[int(opt.gfx)]: settings[k] = Menu.PRESETS[int(opt.gfx)][k]
	Controls.apply(settings.get("keys", {}))
	_apply_settings(false)
	menu = Menu.new();ui.get_child(0).add_child(menu);ui.get_child(0).move_child(menu, 1)
	menu.setup(game, settings)
	menu.cfg_changing.connect(_menu_cfg_changing)
	menu.school_requested.connect( func(): school.open());menu.start_requested.connect( func(): school_lesson = "";_start_pressed());menu.help_requested.connect( func(): _help(true));menu.quit_requested.connect( func(): get_tree().quit());menu.settings_changed.connect(_apply_settings.bind(true))
	if String(r.msg) != "": menu.warn.text = r.msg
	if opt.set != "":
		var d: = {}
		for kv in String(opt.set).split(","):
			var p: = kv.split(":"); var cur = game.get_cfg().get(p[0])
			d[p[0]] = (p[1] == "true") if cur is bool else (float(p[1]) if cur is float else (int(p[1]) if cur is int else p[1]))
		game.set_cfg(d);menu.refresh()
	_to_menu()
	if opt.tab != "":
		for i in menu.tabs.get_tab_count():
			if menu.tabs.get_tab_title(i) == opt.tab: menu.tabs.current_tab = i
	if opt.pick == "venue": menu._open_venues()
	elif opt.pick == "boat": menu._open_boats()
	if opt.find != "": menu.picker.search.text = opt.find;menu.picker._fill()
	if opt.screen in ["play", "chart", "pause", "results", "review", "help_race"]: _start_pressed()
	elif opt.screen == "help": _help(true)
	elif opt.screen == "school":
		school.open(String(opt.lesson))
		if int(opt.answer) == -2: _school_drill("headers", "shifts")   # --answer=-2: start the shifts lesson's drill as its button would
		if int(opt.answer) >= 0:   # --answer=N: open the questions and press option N
			school.asking = true;school._show_action();await get_tree().process_frame;await get_tree().process_frame
			if school.act.get_child_count() > 1 + int(opt.answer): (school.act.get_child(1 + int(opt.answer)) as Button).pressed.emit()


func _save_settings() -> void :
	if game: game.set_extra(JSON.stringify(settings))

func _apply_settings(save: bool) -> void :
	var w: = get_window()
	var want_fs: bool = settings.fullscreen
	if (w.mode == Window.MODE_FULLSCREEN) != want_fs and DisplayServer.get_name() != "headless" and opt.shot == "": w.mode = Window.MODE_FULLSCREEN if want_fs else Window.MODE_WINDOWED
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_ENABLED if settings.vsync else DisplayServer.VSYNC_DISABLED)
	w.content_scale_factor = clampf(float(settings.ui_scale), 0.8, 1.4)
	var vp: = get_viewport()
	vp.msaa_3d = [Viewport.MSAA_DISABLED, Viewport.MSAA_2X, Viewport.MSAA_4X, Viewport.MSAA_8X][clampi(int(settings.msaa), 0, 3)]
	_apply_scale()
	sound.set_volumes(float(settings.vol_master), float(settings.vol_ambient), float(settings.vol_effects))
	if hud: hud.show_help = bool(settings.key_hints)
	_view_settings()
	if save: _save_settings()

func _apply_scale() -> void :
	var drop: float = [1.0, 0.85, 0.75, 0.6, 0.5][clampi(aq_drop, 0, 4)]
	get_viewport().scaling_3d_scale = clampf(float(settings.scale) * drop, 0.35, 1.0)
	_view_settings()

func _gfx() -> Dictionary:
	var d: = {}
	for k in ["preset", "shadows", "ssr", "ssao", "volumetrics", "msaa", "scale", "trees", "distance"]: d[k] = settings[k]
	d["gust_view"] = gust_view and st != St.MENU;d["laylines"] = show_lay;d["aq"] = aq_drop if st != St.MENU else 0
	return d



func _auto_quality(dt: float) -> void :
	if not game.get_cfg().autoQ:
		if aq_drop != 0: aq_drop = 0;_apply_scale()
		return
	aq_hold += dt
	if aq_hold < 2.5: return
	var ms: = dt * 1000.0
	aq_slow = aq_slow + dt if ms > 20.5 else maxf(0.0, aq_slow - dt * 2.0)
	aq_fast = aq_fast + dt if ms < 12.0 else 0.0
	if aq_slow > 2.0 and aq_drop < 4: aq_drop += 1;aq_slow = 0.0;aq_fast = 0.0;aq_hold = 0.0;_apply_scale()
	elif aq_fast > 15.0 and aq_drop > 0: aq_drop -= 1;aq_fast = 0.0;aq_hold = 0.0;_apply_scale()


func _to_menu() -> void :
	if reviewing: reviewing = false;chart.end_review()
	_view_clear();sim = null;game.end_race()
	b_wait = 0.05
	st = St.MENU;help_open = false;overlays.close();hud.visible = false;chart.visible = false;backdrop.visible = true;menu.visible = true;menu.refresh()
	menu.go_btn.grab_focus.call_deferred()
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
	if school_lesson != "": school.open(school_lesson);school_lesson = ""

func _start_pressed() -> void :
	if st != St.MENU and st != St.RESULTS and st != St.PAUSED: return
	if reviewing: reviewing = false;chart.end_review()
	menu.visible = false;hud.visible = false;chart.visible = false
	st = St.LOADING;loading_frames = 0;overlays.show_boot("Building the shoreline...")

func _begin_race() -> bool:
	_view_clear();_backdrop_clear();sim = null
	var ok: bool = game.restart_race() if restart else game.start_race()
	restart = false
	if not ok:
		_to_menu();menu.warn.text = "Could not start the race: " + String(game.last_error());return false
	sim = game.get_sim()
	tac_on = bool(settings.get("view2d", false)) or school_lesson != "" or opt.v2d in ["true", "back"]
	tactics.game = game;tactics.visible = tac_on
	if tac_on:
		tactics.reset(float(game.chart_race(1000.0).get("length", 0.0)), game.get_cfg().mode == "distance")
		var gc: Dictionary = game.get_cfg()
		if String(gc.mode) == "drill" and String(gc.drill).begins_with("sit_"): tactics.span = 170.0   # a rules situation: two boats a few lengths apart
		if not gc.aiSteer and not gc.aiWatch and not gc.aiTactics: game.toast_msg("Tactics view. Tip: Helpers > 'AI steers to the best angles' sails the boat for you, so you only call the tacks", "tip")
	else: _view_build()
	cam_yaw = 0.0;cam_pitch = 0.25;cam_dist = 1.0;look_yaw = 0.0;look_pitch = -0.05;cam_init = false;cam.h_offset = 0.0;cam.v_offset = 0.0
	if opt.orbit != "":
		var f: = String(opt.orbit).split_floats(",")
		if f.size() >= 3: cam_yaw = deg_to_rad(f[0]);cam_pitch = deg_to_rad(f[1]);cam_dist = f[2]
	show_lay = game.get_cfg().aLay;gust_view = false;finish_wall = -1.0;results_shown = false;aq_hold = 0.0;aq_slow = 0.0
	_set_big_map(false);chart.game = game;chart.show_lay = show_lay
	if opt.shot != "": chart.budget = 500.0
	var show_hud: bool = opt.hud != "false"
	backdrop.visible = false;hud.visible = show_hud;chart.visible = show_hud and not tac_on;overlays.close();st = St.PLAY
	_layout()
	return true

func _help(open: bool) -> void :
	help_open = open
	if open: overlays.show_help(settings)
	elif st == St.PAUSED: overlays.show_pause()
	else: overlays.close()

func _pause(on: bool) -> void :
	if on and st == St.PLAY: st = St.PAUSED;overlays.show_pause()
	elif not on and st == St.PAUSED: st = St.PLAY;overlays.close()

func _show_results() -> void :
	results_shown = true;st = St.RESULTS;overlays.show_results(game.results())
	if school_lesson != "" and hud_data.get("finished", false): school.mark_done(school_lesson)

# A lesson's drill: the menu is set to that drill and the race starts; the school comes back when it is over
func _school_drill(id: String, lesson: String) -> void :
	game.set_cfg({"mode": "drill", "drill": id});menu.refresh()
	school_lesson = lesson;school.visible = false;_start_pressed()

func _overlay_action(a: String) -> void :
	match a:
		"resume": _pause(false)
		"restart": restart = true;_start_pressed()
		"menu": _to_menu()
		"help": _help(true)
		"help_back": _help(false)
		"again": _start_pressed()
		"keep": st = St.PLAY;overlays.close()
		"review": _review(true)
		"quit": get_tree().quit()

# Race review: the results screen gives way to the big chart with every boat's track and a scrub bar
func _review(on: bool) -> void :
	if on:
		if st != St.RESULTS or reviewing: return
		overlays.close();review_vis = chart.visible;chart.visible = true;_set_big_map(true)
		if chart.begin_review(game.review()): reviewing = true
		else: _review_end()
	elif reviewing: _review_end()

func _review_end() -> void :
	reviewing = false;chart.end_review();_set_big_map(false);chart.visible = review_vis
	if st == St.RESULTS: overlays.show_results(game.results())

func _set_big_map(on: bool) -> void :
	big_map = on;chart.mode = "big" if on else "mini";chart.slot = 1 if on else 0;chart.req_span = 0.0;chart.over_key = ""
	if on: chart.reset_view(hud_data.get("mode", "") == "distance")
	hud.big_chart = on;_layout()
	if tac_on: chart.visible = on and hud.visible

func _layout() -> void :
	if chart == null: return
	var s: Vector2 = ui.get_child(0).size; var k: float = hud.K
	if big_map: chart.position = Vector2(40 * k, 90 * k);chart.size = Vector2(s.x - 80 * k, s.y - 130 * k)
	else:
		var sz: = 250.0 * k;chart.position = Vector2(s.x - sz - 16 * k, s.y - sz - 16 * k);chart.size = Vector2(sz, sz)
	hud.dial_pos = Vector2(chart.position.x - 104 * k, s.y - 122 * k)


func _process(dt: float) -> void :
	wall += dt;frame += 1
	match st:
		St.BOOT:
			boot_step += 1
			if boot_step == 3: _boot()
		St.LOADING:
			loading_frames += 1
			if loading_frames >= 3 and _begin_race():
				if float(opt.twa) > 0.0: _dev_twa(float(opt.twa))
				var warm: float = opt.warm
				while warm > 0.0: game.step(2.0);warm -= 2.0
				_frame(0.0)
		St.PLAY: _frame(dt)
		St.PAUSED, St.RESULTS: _frame(0.0)
		St.MENU: sound.silence(dt);_backdrop_frame(dt)
	_shots()

func _frame(dt: float) -> void :
	if sim == null: return
	if dt > 0.0 and not help_open:
		_read_controls(dt)
		var t0: = Time.get_ticks_usec()
		for e in game.step(dt): sound.event(e.type, e.flag)
		perf.sim_ms = lerpf(perf.sim_ms, (Time.get_ticks_usec() - t0) / 1000.0, 0.1)
		var au: Dictionary = game.audio_state()
		if view and not au.is_empty():
			var wx: Dictionary = view.weather()
			if not wx.is_empty(): au["rain"] = clampf(maxf(float(au.rain), float(wx.rain)), 0.0, 1.0);au["squall"] = 0.0
		sound.update(au, dt)
		_auto_quality(dt)
	else: sound.silence(0.05)
	var p0: = Time.get_ticks_usec()
	hud_data = game.hud();hud.set_data(hud_data)
	var p1: = Time.get_ticks_usec()
	var cr: Dictionary = game.chart_race(maxf(chart.span, tactics.span * 3.0) if tac_on else chart.span)
	chart.show_lay = show_lay;chart.tick(cr)
	if tac_on:
		tactics.top_inset = 86.0 * hud.K;tactics.step_tilt(dt);_tilt_stage(dt);tactics.tick(cr)
	var p2: = Time.get_ticks_usec()
	_update_camera(dt)
	_view_update(dt)
	if view: view.prof["hud"] = view.prof.get("hud", 0) + p1 - p0;view.prof["chart"] = view.prof.get("chart", 0) + p2 - p1;view.prof["sim"] = view.prof.get("sim", 0.0) + perf.sim_ms * 1000.0
	if hud_data.get("has_course", false) and hud_data.get("finished", false) and not results_shown and st == St.PLAY:
		if finish_wall < 0.0: finish_wall = wall
		if wall - finish_wall > 3.0: _show_results()
	perf.extra = "x%d  3D %d%%  %s" % [int(game.time_scale()), int(round(get_viewport().scaling_3d_scale * 100.0)), View.TIER_NAMES[clampi(view.tier, 0, 3)] if view else ""]
	if perf.visible:
		perf_t += dt
		if perf_t > 5.0: perf_t = 0.0;_perf_log("")

func _read_controls(dt: float) -> void :
	var back: = Input.is_joy_button_pressed(0, JOY_BUTTON_BACK)
	var steer: = Input.get_axis("steer_port", "steer_stbd")
	var lx: = Input.get_joy_axis(0, JOY_AXIS_LEFT_X)
	if absf(lx) > 0.05: steer += lx
	if Input.is_action_pressed("fine"): steer *= 0.35
	var sheet: = Input.get_axis("sheet_in", "sheet_out"); var jib: = Input.get_axis("jib_in", "jib_out")
	if tac_on:   # the tactics view: Ctrl + arrows (or Page Up / Page Down) tilt and turn the view instead of steering
		var ctrl: = Input.is_key_pressed(KEY_CTRL)
		var tv: = (1.0 if Input.is_key_pressed(KEY_PAGEUP) or (ctrl and Input.is_key_pressed(KEY_UP)) else 0.0) - (1.0 if Input.is_key_pressed(KEY_PAGEDOWN) or (ctrl and Input.is_key_pressed(KEY_DOWN)) else 0.0)
		var tu: = (1.0 if ctrl and Input.is_key_pressed(KEY_RIGHT) else 0.0) - (1.0 if ctrl and Input.is_key_pressed(KEY_LEFT) else 0.0)
		if tv != 0.0 or tu != 0.0: tactics.tilt_by(tv * dt * 0.9, tu * dt * 1.2)
		var zk: = (1.0 if Input.is_key_pressed(KEY_MINUS) or Input.is_key_pressed(KEY_KP_SUBTRACT) else 0.0) - (1.0 if Input.is_key_pressed(KEY_EQUAL) or Input.is_key_pressed(KEY_PLUS) or Input.is_key_pressed(KEY_KP_ADD) else 0.0)
		if zk != 0.0: tactics.zoom(zk * dt * 1.4)
		if ctrl and (Input.is_key_pressed(KEY_UP) or Input.is_key_pressed(KEY_DOWN) or Input.is_key_pressed(KEY_LEFT) or Input.is_key_pressed(KEY_RIGHT)): steer = 0.0;sheet = 0.0
	var tr: = Input.get_joy_axis(0, JOY_AXIS_TRIGGER_LEFT) - Input.get_joy_axis(0, JOY_AXIS_TRIGGER_RIGHT)
	if absf(tr) >= 0.08:
		if back: jib += tr
		else: sheet += tr
	var hike: = (1.0 if Input.is_action_pressed("hike_out") else 0.0) - (1.0 if Input.is_action_pressed("hike_in") else 0.0)
	var ctl: = Input.get_axis("ctl_ease", "ctl_pull")
	if back: ctl += (1.0 if Input.is_joy_button_pressed(0, JOY_BUTTON_DPAD_UP) else 0.0) - (1.0 if Input.is_joy_button_pressed(0, JOY_BUTTON_DPAD_DOWN) else 0.0)
	game.set_input(clampf(steer, -1, 1), sheet, jib, hike, ctl, big_map)

	var rs: = Vector2(Input.get_joy_axis(0, JOY_AXIS_RIGHT_X), Input.get_joy_axis(0, JOY_AXIS_RIGHT_Y))
	if rs.length() > 0.12:
		if big_map: chart.pan(rs, dt)
		elif cam_mode == Cam.HELM: look_yaw -= rs.x * dt * 1.6;look_pitch = clampf(look_pitch - rs.y * dt, -0.9, 0.9)
		else: cam_yaw -= rs.x * dt * 1.8;cam_pitch = clampf(cam_pitch + rs.y * dt * 1.2, 0.03, 1.45)

func _toast(text: String) -> void :
	game.toast_msg(text, "tip")

func _unhandled_input(ev: InputEvent) -> void :
	if st != St.PLAY and ev is InputEventMouseMotion: Input.set_default_cursor_shape(Input.CURSOR_ARROW);hud_drag = {}
	if ev.is_action_pressed("fullscreen"):
		settings.fullscreen = not settings.fullscreen;_apply_settings(true)
		if menu: menu.refresh()
		return
	if ev.is_action_pressed("perf"): perf.visible = not perf.visible;perf_t = 0.0;_perf_log("F3 on" if perf.visible else "F3 off");return
	if st == St.BOOT or st == St.LOADING or st == St.ERROR: return
	var cancel: = ev.is_action_pressed("ui_cancel") or ev.is_action_pressed("pause")
	if help_open:
		if cancel and overlays.capture_action == "": _help(false)
		return
	match st:
		St.MENU:
			if school.visible:
				if cancel: school.close()
				return
			if ev.is_action_pressed("help"): _help(true)
			return
		St.PAUSED:
			if cancel: _pause(false)
			return
		St.RESULTS:
			if cancel:
				if reviewing: _review(false)
				else: _to_menu()
			return

	if ev is InputEventJoypadButton and ev.pressed:
		var back: = Input.is_joy_button_pressed(0, JOY_BUTTON_BACK)
		match ev.button_index:
			JOY_BUTTON_DPAD_UP:
				if not back: game.action("warp_up")
			JOY_BUTTON_DPAD_DOWN:
				if not back: game.action("warp_down")
			JOY_BUTTON_DPAD_LEFT:
				if back: game.action("ctl_prev")
				else: _toggle_lay()
			JOY_BUTTON_DPAD_RIGHT:
				if back: game.action("ctl_next")
				else: _toggle_gust()
			JOY_BUTTON_RIGHT_STICK:
				look_yaw = 0.0;look_pitch = -0.05;cam_yaw = 0.0
	if ev is InputEventMouseButton:
		if ev.button_index == MOUSE_BUTTON_LEFT and hud.visible:
			# the trim panel takes the mouse first: its bars are sliders, its chips are buttons
			if ev.pressed:
				var hit: Dictionary = hud.hit_at(hud.make_canvas_position_local(ev.position))
				if not hit.is_empty():
					if String(hit.kind) == "action": game.action(String(hit.index))
					else: hud_drag = hit;_hud_slide(ev.position)
					return
			elif not hud_drag.is_empty(): hud_drag = {};return
		if tac_on and ev.pressed and ev.button_index == MOUSE_BUTTON_LEFT and tactics.click(tactics.make_canvas_position_local(ev.position)): return
		if ev.button_index == MOUSE_BUTTON_LEFT or ev.button_index == MOUSE_BUTTON_RIGHT: view_drag = ev.pressed
		elif tac_on and ev.pressed and (ev.button_index == MOUSE_BUTTON_WHEEL_UP or ev.button_index == MOUSE_BUTTON_WHEEL_DOWN):
			# the wheel tilts the view (forward: up toward 3D, back: down to the flat map); with Ctrl held it zooms
			var up: bool = ev.button_index == MOUSE_BUTTON_WHEEL_UP
			if ev.ctrl_pressed: tactics.zoom(-0.15 if up else 0.15)
			else: tactics.tilt_by(0.105 if up else -0.105)
		elif ev.pressed and (ev.button_index == MOUSE_BUTTON_WHEEL_UP or ev.button_index == MOUSE_BUTTON_WHEEL_DOWN):
			cam_dist = clampf(cam_dist * exp(-0.12 if ev.button_index == MOUSE_BUTTON_WHEEL_UP else 0.12), 0.25, 40.0 if cam_mode == Cam.TOP else 12.0)
		return
	if ev is InputEventMouseMotion:
		if not hud_drag.is_empty():
			if ev.button_mask & MOUSE_BUTTON_MASK_LEFT: _hud_slide(ev.position)
			else: hud_drag = {}
			return
		if hud.visible and not view_drag:
			var over: bool = not hud.hit_at(hud.make_canvas_position_local(ev.position)).is_empty()
			Input.set_default_cursor_shape(Input.CURSOR_POINTING_HAND if over else Input.CURSOR_ARROW)
		if view_drag and tac_on and (ev.button_mask & MOUSE_BUTTON_MASK_RIGHT): tactics.tilt_by( - ev.relative.y * 0.006, ev.relative.x * 0.006)
		elif view_drag and tac_on: tactics.pan_px(ev.relative)
		elif view_drag:
			if cam_mode == Cam.HELM: look_yaw -= ev.relative.x * 0.004;look_pitch = clampf(look_pitch - ev.relative.y * 0.003, -0.9, 0.9)
			else: cam_yaw -= ev.relative.x * 0.005;cam_pitch = clampf(cam_pitch + ev.relative.y * 0.004, 0.03, 1.45)
		return
	if ev.is_echo(): return
	if cancel: _pause(true)
	elif ev.is_action_pressed("help"): _help(true)
	elif ev is InputEventKey and ev.pressed and ev.keycode == KEY_F2: _toggle_tactics()
	elif tac_on and ev is InputEventKey and ev.pressed and ev.keycode == KEY_HOME: tactics.flat()
	elif tac_on and ev.is_action_pressed("camera"): tactics.wind_up = not tactics.wind_up
	elif tac_on and ev.is_action_pressed("chart_follow") and not big_map: tactics.follow = true
	elif ev.is_action_pressed("camera"): cam_mode = (cam_mode + 1) % 3
	elif ev.is_action_pressed("cam_chase"): cam_mode = Cam.CHASE
	elif ev.is_action_pressed("cam_helm"): cam_mode = Cam.HELM
	elif ev.is_action_pressed("cam_top"): cam_mode = Cam.TOP
	elif ev.is_action_pressed("chart"): _set_big_map( not big_map)
	elif ev.is_action_pressed("chart_follow") and big_map: chart.follow = true
	elif ev.is_action_pressed("laylines"): _toggle_lay()
	elif ev.is_action_pressed("gust_view"): _toggle_gust()
	elif ev.is_action_pressed("hike_out") and hud_data.get("capsized", false): game.action("right")
	else:
		for a in ["tack", "autotrim", "kite", "autopilot", "coach", "warp_up", "warp_down", "ctl_prev", "ctl_next", "ctl_reset", "protest", "penalty"]:
			if ev.is_action_pressed(a): game.action(a);break

# Dragging a bar on the trim panel: the mouse's place along the bar is the new setting
func _hud_slide(at: Vector2) -> void :
	var tr: Rect2 = hud_drag.track
	var v: = clampf((hud.make_canvas_position_local(at).x - tr.position.x) / maxf(tr.size.x, 1.0), 0.0, 1.0)
	if String(hud_drag.kind) == "control": game.hud_set("control", int(hud_drag.index), v)
	else: game.hud_set(String(hud_drag.index), 0, v)

func _toggle_lay() -> void :
	show_lay = not show_lay;_view_settings()

func _toggle_gust() -> void :
	gust_view = not gust_view;_toast("Gust view on - darker water is more wind" if gust_view else "Gust view off");_view_settings()


func _update_camera(dt: float) -> void :
	var c: Dictionary = game.camera_info()
	if c.is_empty(): return
	if tac_on and tactics.in3d():
		cam.global_transform = tactics.camera_xform();cam.fov = tactics.FOV;cam.h_offset = 0.0;cam.v_offset = 0.0;cam_init = false
		return
	var pos: Vector3 = c.pos; var psi: float = c.psi; var loa: float = c.loa
	if cam_mode == Cam.HELM:
		var side: float = c.side
		var roll: float = ( - signf(float(c.phi)) * 1.45) if c.capsized else - float(c.phi)
		var local: = Vector3(side * maxf(0.2, minf(float(c.beam) / 2.0 + 0.15, float(c.hike_x) + 0.1)), float(c.freeboard) + (0.62 if c.dinghy else 1.34), float(c.eye_x) + 0.1)   # keelboats: sitting up on the high side, looking over the crew on the rail
		var pose: = Transform3D(Basis(Vector3.UP, - psi) * Basis(Vector3.BACK, roll), Vector3(pos.x, float(c.heave) - float(c.tc) * 0.15, pos.z))
		cam.global_transform = Transform3D(Basis(Vector3.UP, - psi + look_yaw) * Basis(Vector3.RIGHT, look_pitch) * Basis(Vector3.BACK, roll * 0.35), pose * local)
		cam.fov = 62.0;cam_init = false
	elif cam_mode == Cam.TOP:
		cam.global_transform = Transform3D(Basis(Vector3.RIGHT, - PI / 2.0), Vector3(pos.x, 80.0 * cam_dist * sqrt(loa / 4.0), pos.z))
		cam.fov = 55.0;cam_init = false
	else:
		var d: = (loa * 3.2 + 6.0) * cam_dist; var ty: float = float(c.mast) * 0.35
		var want: = Vector3(pos.x - sin(psi - cam_yaw) * d * cos(cam_pitch), ty + d * sin(cam_pitch), pos.z + cos(psi - cam_yaw) * d * cos(cam_pitch))
		if not cam_init or Vector2(cam_s.x - want.x, cam_s.z - want.z).length() > 150.0: cam_s = want;cam_init = true
		cam_s = cam_s.lerp(want, 1.0 - exp( - dt * 4.0)) if dt > 0.0 else cam_s
		var p: = Vector3(cam_s.x, maxf(cam_s.y, 1.2), cam_s.z)
		var ground: float = game.ground_height(p)
		if ground > 0.0: p.y = maxf(p.y, ground + 3.0)
		cam.fov = 55.0
		cam.look_at_from_position(p, Vector3(pos.x, ty, pos.z), Vector3.UP)
	if opt.view != "":
		var f: = String(opt.view).split_floats(",")
		if f.size() >= 5: cam.global_transform = Transform3D(Basis(Vector3.UP, deg_to_rad(f[3])) * Basis(Vector3.RIGHT, deg_to_rad(f[4])), Vector3(f[0], f[1], f[2]));cam.fov = 55.0
	elif opt.tcam != "" and view and view.fleet:
		var q: = String(opt.tcam).split(":"); var tgt: = Vector3.ZERO; var key: String = q[0]
		if key == "mo":
			if view.moored_count() > 0:
				var best: = 1000000000.0
				for x in view.ro._moor.xforms:
					if x.origin.length() < best: best = x.origin.length();tgt = x.origin + Vector3(0, 2, 0)
		elif key == "g":
			if view._ghost: tgt = view._ghost.position + Vector3(0, 1.2, 0)
		elif key.begins_with("b"): tgt = view.fleet.boat_xform(int(key.substr(1))).origin + Vector3(0, 1.2, 0)
		else:
			var ms: Array = view.fleet.api.marks()
			for i in ms.size():
				if (key == "cb" and ms[i].kind == "committee") or (key == "fb" and ms[i].kind == "finboat") or key == "m%d" % i:
					tgt = ms[i].xform.origin + Vector3(0, 1.5 if key.begins_with("m") else 3.0, 0)
		if q.size() >= 4:
			var brg: = deg_to_rad(float(q[2])); var el: = deg_to_rad(float(q[3]))
			if q[2] == "o": brg = atan2( - tgt.x, tgt.z)
			elif q[2].begins_with("r") and key.begins_with("b"):
				var fw: Vector3 = - view.fleet.boat_xform(int(key.substr(1))).basis.z
				brg = atan2(fw.x, - fw.z) + deg_to_rad(float(q[2].substr(1)))
			cam.fov = float(q[4]) if q.size() > 4 else 55.0
			cam.look_at_from_position(tgt + Vector3(sin(brg) * cos(el), sin(el), - cos(brg) * cos(el)) * float(q[1]), tgt, Vector3.UP)


func _view_build() -> void :
	view = View.new();add_child(view)
	view.lightning.connect( func(d): sound.thunder(d))
	view.build(sim, game, {"race": true, "gfx": _gfx(), "prime": true, "weather": opt.wx})
	if opt.kite == "true" and view.fleet: view.fleet.api.set_kite(view.fleet.player, true, true)

# The tactics view tilted: a bare 3D scene (the chart laid flat, the real boats and marks) under the 2D drawing.
# It is built the first time the view is tilted; a race started in 3D already has its boats and uses those.
func _tilt_stage(dt: float) -> void :
	if tactics.tilt <= 0.004 and tactics.tilt_to <= 0.0:
		if view and view.stage_on: view.set_stage(false, cam);view.visible = false
		return
	if view == null:
		view = View.new();add_child(view)
		view.build(sim, game, {"race": false, "gfx": _gfx(), "minimal": true})
	if view.fleet == null: tactics.flat();return
	view.visible = true;view.set_stage(true, cam)
	tactics.cam3 = cam;tactics.origin = view.origin
	if tactics.tex != null: view.stage_chart(tactics.tex, tactics.tex_c, tactics.tex_span)
	cam.global_transform = tactics.camera_xform();cam.fov = tactics.FOV
	view.helm_view = false;view.update(dt, cam)

func _view_update(dt: float) -> void :
	if view and not tac_on: view.helm_view = cam_mode == Cam.HELM;view.update(dt, cam)

# F2: between the tactics view and 3D. The 3D world is only built the first time it is wanted.
func _toggle_tactics() -> void :
	tac_on = not tac_on;tactics.visible = tac_on
	if tac_on: tactics.reset(float(game.chart_race(1000.0).get("length", 0.0)), game.get_cfg().mode == "distance")
	else:
		if view and view.minimal: cam.environment = null;view.clear();view.free();view = null   # only the boats were built: now the whole world is wanted
		if view == null: _view_build()
		view.set_stage(false, cam);cam_init = false
	if view: view.visible = not tac_on
	chart.visible = hud.visible and (not tac_on or big_map)

func _view_settings() -> void :
	if view: view.apply_settings(_gfx())
	elif bview: bview.apply_settings(_gfx())

func _view_clear() -> void :
	if tactics: tactics.visible = false
	if view: cam.environment = null;view.clear();view.free();view = null




func _backdrop_clear() -> void :
	b_swap = false
	if bview: bview.clear();bview.free();bview = null
	bsim = null
	if st == St.MENU or st == St.BOOT: backdrop.visible = true

func _menu_cfg_changing(key: String) -> void :
	if key in ["boat", "hullPaint", "stripePaint", "boatName"] and bview != null:
		b_swap = true;b_wait = 0.3
	elif key in ["port", "distanceRace", "mode", "boat", "tod", "season", "seasonRaces"]:
		_backdrop_clear();b_wait = 0.7

# Test shots only (--twa=155): put the player's boat on a given true wind angle before the picture is taken, and, with
# LFX_SUNREL=<degrees off the bow>,<elevation>, put the sun somewhere known relative to her.
func _dev_twa(target: float) -> void :
	var before: float = absf(float(game.hud().twa))
	game.set_input(0.6, 0, 0, 0, 0, false)
	for i in 8: game.step(0.25)
	var sgn: float = 1.0 if absf(float(game.hud().twa)) > before else -1.0
	for i in 600:
		var e: float = target - absf(float(game.hud().twa))
		if absf(e) < 1.5: break
		game.set_input(clampf(e * 0.04, -0.7, 0.7) * sgn, 0, 0, 0, 0, false);game.step(0.25)
	game.set_input(0, 0, 0, 0, 0, false)
	for i in 80: game.step(0.25)
	var h: Dictionary = game.hud()
	print("DEV twa %.0f (%.2f rad) heading %.0f speed %.1f" % [float(h.twa), float(h.twa_rad), float(h.heading), float(h.speed)])
	_dev_hdg = float(h.heading)
	var rel: PackedFloat64Array = OS.get_environment("LFX_SUNREL").split_floats(",", false)
	if rel.size() == 2 and view and view.world and view.world.sky: view.world.sky._dev_sun = PackedFloat64Array([float(h.heading) + rel[0], rel[1]])

func set_cfg(d: Dictionary) -> void :
	_backdrop_clear();b_wait = 0.7;game.set_cfg(d)
	if menu: menu.refresh()

func _backdrop_frame(dt: float) -> void :
	if opt.backdrop == "false": return
	if bview == null:
		if b_wait < 0.0 or (menu and menu.picker.visible): return
		b_wait -= dt
		if b_wait > 0.0: return
		b_wait = -1.0
		var t0: = Time.get_ticks_msec()
		bsim = game.backdrop_sim()
		if OS.get_environment("LFX_TIME") != "": print("TIME backdrop_sim ", Time.get_ticks_msec() - t0)
		if bsim == null: return
		bsim.set_assists(true, true, true, true)
		bview = View.new();add_child(bview)
		if not bview.build(bsim, game, {"race": false, "gfx": _gfx(), "prime": true, "prime_ms": 1500}):
			_backdrop_clear();return
		for i in 8: bsim.step(0.25)
		backdrop.visible = false
	if b_swap and not (menu and menu.picker.visible):
		b_wait -= dt
		if b_wait <= 0.0:
			b_swap = false;b_wait = -1.0
			bview.swap_begin();bsim = null
			bsim = game.backdrop_sim()
			if bsim == null or not bview.swap_sim(bsim, _gfx()):
				_backdrop_clear();b_wait = 0.05;return
			bsim.set_assists(true, true, true, true)
			for i in 8: bsim.step(0.25)
	bsim.step(minf(dt, 0.1))
	b_angle += dt * 0.05
	var fl: Node3D = bview.fleet
	var t: Vector3 = fl.boat_xform(fl.player).origin
	var info: Dictionary = fl.boats[fl.player].info
	var loa: float = info.loa; var d: = loa * 2.4 + 7.0
	var target: = Vector3(t.x, float(info.mast_top) * 0.42, t.z)
	var p: = target + Vector3(sin(b_angle) * d, float(info.mast_top) * 0.12 + 1.6, cos(b_angle) * d)
	var ground: float = game.ground_height(p)
	if ground > 0.0: p.y = maxf(p.y, ground + 3.0)
	cam.fov = 50.0;cam.look_at_from_position(p, target, Vector3.UP)


	cam.h_offset = - d * 0.28;cam.v_offset = float(info.mast_top) * 0.16
	bview.update(dt, cam)


func _perf_log(note: String) -> void :
	var path: = OS.get_executable_path().get_base_dir().path_join("perf.log") if OS.has_feature("template") else "user://perf.log"
	var f: = FileAccess.open(path, FileAccess.READ_WRITE) if FileAccess.file_exists(path) else FileAccess.open(path, FileAccess.WRITE)
	if f == null:
		path = "user://perf.log";f = FileAccess.open(path, FileAccess.READ_WRITE) if FileAccess.file_exists(path) else FileAccess.open(path, FileAccess.WRITE)
	if f == null: return
	f.seek_end()
	var avg: = 0.0; var worst: = 0.0
	for x in perf.hist: avg += x;worst = maxf(worst, x)
	avg /= maxf(1.0, perf.hist.size())
	var rs: = RenderingServer
	var line: = "%s  v%s  %s  %s  %dx%d  3D %d%%  %d fps  %.1f ms avg  %.1f ms worst  sim %.2f ms  draws %d  prims %d  vmem %.0f MB" % [Time.get_datetime_string_from_system(), VERSION, state_name(), rs.get_video_adapter_name(), 
		get_window().size.x, get_window().size.y, int(round(get_viewport().scaling_3d_scale * 100.0)), Engine.get_frames_per_second(), avg, worst, perf.sim_ms, 
		rs.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME), rs.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME), rs.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) / 1048576.0]
	var v: Node3D = view if view else bview
	if v:
		var sd: Dictionary = v.stats()
		line += "  tier %s  chunks %d  trees %d  boats %d  moored %d  chunk %.0f ms" % [sd.get("tier", ""), sd.get("chunks", 0), sd.get("trees", 0), sd.get("boats", 0), sd.get("moored", 0), sd.get("chunk_ms_avg", 0.0)]
	if note != "": line += "  [" + note + "]"
	f.store_line(line);f.close()
	if note == "F3 on" and sim: _toast("Performance numbers are being written to " + ProjectSettings.globalize_path(path))


func state_name() -> String:
	return St.keys()[st]

func fast_forward(sim_seconds: float, until_finished: = false) -> bool:
	var t0: float = game.hud().time
	while true:
		for e in game.step(2.0): pass
		var h: Dictionary = game.hud()
		if until_finished and h.get("finished", false): return true
		if float(h.time) - t0 >= sim_seconds: return false
	return false


var run_next: = 15.0
var run_n: = 0
func _soak() -> void :
	if st != St.PLAY or sim == null: return
	var t: float = float(hud_data.get("time", 0.0))
	if t >= run_next:
		run_next += 15.0;run_n += 1
		cam_mode = run_n % 3
		if run_n % 2 == 0: _toggle_gust()
		if run_n % 3 == 1: game.action("kite");_toggle_lay()
		if run_n % 4 == 2: game.action("tack")
		if run_n == 5: perf.visible = true;_perf_log("soak")
		if run_n == 2: aq_drop = 2;_apply_scale()   # a tier change mid-race (what auto-quality does on a slow machine)
		if run_n == 3:
			print("SOAK tier drop: ", view.stats() if view else {})
			aq_drop = 0;_apply_scale()
	if t >= float(opt.run):
		if view:
			var ps: = ""
			for k in view.prof:
				if k != "n": ps += "%s %.2f  " % [k, float(view.prof[k]) / maxf(1.0, float(view.prof.n)) / 1000.0]
			print("PROF ms/frame  ", ps)
			print("PEAK usec  ", view.peak)
			if view.world: print("PEAK world usec  ", view.world.peak)
			if view.fleet: print("PROF fleet usec/frame [sail shape, sail upload, crew shape, crew upload, wake] ", view.fleet.prof.map( func(x): return int(x / maxf(1.0, float(view.prof.n)))))
		print("RUN OK  sim %.0f s  frames %d  %s" % [t, frame, view.stats() if view else {}])
		_to_menu();get_tree().quit()

func _shots() -> void :
	if float(opt.run) > 0.0: _soak();return
	if opt.shot == "" or st == St.BOOT or st == St.LOADING: return
	RenderingServer.render_loop_enabled = frame < 3 or frame >= int(opt.frames) - 8   # (a still needs only its last frames drawn: software rendering is slow)
	if frame == 12:
		match opt.screen:
			"chart": _set_big_map(true)
			"pause": _pause(true)
			"help_race": _help(true)
			"results": fast_forward(3600.0, true);_show_results()
			"review":
				fast_forward(3600.0, true);_show_results();_review(true)
				if float(opt.rvt) > -1e8: chart.review_t = float(opt.rvt);chart.scrub.set_value_no_signal(chart.review_t);chart._bar_text()
		if opt.gust == "true" and sim: _toggle_gust()
		if opt.v2d in ["toggle", "back"]: _toggle_tactics()   # --v2d=true tactics view; toggle: 3D then F2; back: tactics then F2
		if String(opt.tilt) != "" and tac_on:   # --tilt=degrees[:turn degrees[:metres across]]  the tactics view tilted
			var tq: = String(opt.tilt).split_floats(":")
			tactics.tilt_by(deg_to_rad(tq[0]), deg_to_rad(tq[1]) if tq.size() > 1 else 0.0);tactics.tilt = tactics.tilt_to
			if tq.size() > 2: tactics.span = tq[2]
		if String(opt.click) != "":   # --click=x:y[:x2:y2]  press at x,y (and drag to x2,y2), as the mouse would
			var cq: PackedStringArray = String(opt.click).split(":")
			var c0: = Vector2(float(cq[0]), float(cq[1])); var c1: = c0 if cq.size() < 4 else Vector2(float(cq[2]), float(cq[3]))
			var e1: = InputEventMouseButton.new();e1.button_index = MOUSE_BUTTON_LEFT;e1.pressed = true;e1.position = c0;e1.button_mask = MOUSE_BUTTON_MASK_LEFT;_unhandled_input(e1)
			var e2: = InputEventMouseMotion.new();e2.position = c1;e2.button_mask = MOUSE_BUTTON_MASK_LEFT;_unhandled_input(e2)
			var e3: = InputEventMouseButton.new();e3.button_index = MOUSE_BUTTON_LEFT;e3.pressed = false;e3.position = c1;_unhandled_input(e3)
			print("CLICK ", c0, " -> ", c1, "  hits ", hud.hits.size(), "  hit ", hud.hit_at(c0))
		if opt.cam == "helm": cam_mode = Cam.HELM;_update_camera(0.0)
		elif opt.cam == "top": cam_mode = Cam.TOP
	if frame == int(opt.frames):
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(opt.shot)
		print("SHOT ", opt.shot, " state=", state_name(), " hud=", hud_data.get("clock_text", ""), " speed=", hud_data.get("speed", 0.0));if view: print("STATS ", view.stats())
		if view and view._ghost: print("GHOST visible=", view._ghost.visible, " at ", view._ghost.position, " player ", view.fleet.boat_xform(view.fleet.player).origin)
		if opt.perf == "true":
			var v: Node3D = view if view else bview
			if v: print("STATS ", v.stats())
		# LFX_SUNSWEEP="az:el;az:el;..." (azimuth off the bow after --twa): the same picture again with the sun moved, as <shot>_0.png, _1 ...
		var sweep: PackedStringArray = OS.get_environment("LFX_SUNSWEEP").split(";", false)
		for k in sweep.size():
			if not (view and view.world and view.world.sky): break
			var sq: PackedFloat64Array = sweep[k].split_floats(":")
			view.world.sky._dev_sun = PackedFloat64Array([_dev_hdg + sq[0], sq[1]])
			for i in 6: await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(String(opt.shot).get_basename() + "_%d.png" % k)
		get_tree().quit()
