extends Control
# Sailing school: short lessons on how a race works, the right-of-way rules and tactics. Each lesson is a moving
# diagram, a few plain sentences and then either questions to answer or a drill to sail (LfxGame's drill mode).
# Progress (which lessons are done) lives in the shell settings under "school".

const T: = preload("res://ui/theme.gd")
const Diagram: = preload("res://ui/school_diagram.gd")
const Lessons: = preload("res://ui/school_lessons.gd")
signal closed
signal start_drill(id: String, lesson: String)
signal progress_changed

var progress: Dictionary = {}
var current: = 0
var q_index: = 0
var q_right: = 0
var asking: = false
var list_box: VBoxContainer
var list_btns: Array = []
var title: Label
var kicker: Label
var diagram: Control
var body: Label
var act: VBoxContainer
var count: Label
var next_btn: Button

func _ready() -> void :
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);mouse_filter = Control.MOUSE_FILTER_STOP;visible = false
	var dim: = ColorRect.new();dim.color = Color("0b1722");dim.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);add_child(dim)
	var cc: = CenterContainer.new();cc.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);add_child(cc)
	var hb: = HBoxContainer.new();hb.add_theme_constant_override("separation", 26);cc.add_child(hb)
	# the list of lessons
	var lv: = VBoxContainer.new();lv.custom_minimum_size = Vector2(330, 800);lv.add_theme_constant_override("separation", 6);hb.add_child(lv)
	lv.add_child(T.label("Sailing school", 30, T.TXT, true))
	count = T.label("", 13, T.DIM);lv.add_child(count)
	var sc: = ScrollContainer.new();sc.size_flags_vertical = Control.SIZE_EXPAND_FILL;sc.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED;lv.add_child(sc)
	list_box = VBoxContainer.new();list_box.size_flags_horizontal = Control.SIZE_EXPAND_FILL;list_box.add_theme_constant_override("separation", 4);sc.add_child(list_box)
	var group: = ""
	for i in Lessons.LIST.size():
		var L: Dictionary = Lessons.LIST[i]
		if String(L.group) != group:
			group = L.group
			var gl: = T.label(group.to_upper(), 12, T.ACC, true);gl.custom_minimum_size = Vector2(0, 26);gl.vertical_alignment = VERTICAL_ALIGNMENT_BOTTOM;list_box.add_child(gl)
		var b: = Button.new();b.alignment = HORIZONTAL_ALIGNMENT_LEFT;b.custom_minimum_size = Vector2(310, 34);b.add_theme_font_size_override("font_size", 14)
		b.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS;b.clip_text = true
		b.pressed.connect(show_lesson.bind(i));list_box.add_child(b);list_btns.append(b)
	var cb: = Button.new();cb.text = "Back to the menu";cb.custom_minimum_size = Vector2(0, 44);cb.pressed.connect( func(): close());lv.add_child(cb)
	# the lesson
	var p: = PanelContainer.new();p.custom_minimum_size = Vector2(860, 800);hb.add_child(p)
	var v: = VBoxContainer.new();v.add_theme_constant_override("separation", 10);p.add_child(v)
	kicker = T.label("", 12, T.ACC, true);v.add_child(kicker)
	title = T.label("", 26, T.TXT, true);v.add_child(title)
	diagram = Diagram.new();diagram.custom_minimum_size = Vector2(810, 300);v.add_child(diagram)
	body = T.label("", 15, T.TXT);body.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;body.custom_minimum_size = Vector2(810, 0);v.add_child(body)
	act = VBoxContainer.new();act.add_theme_constant_override("separation", 8);act.size_flags_vertical = Control.SIZE_EXPAND_FILL;v.add_child(act)
	var nh: = HBoxContainer.new();nh.add_theme_constant_override("separation", 10);nh.alignment = BoxContainer.ALIGNMENT_END;v.add_child(nh)
	var pb: = Button.new();pb.text = "Previous";pb.custom_minimum_size = Vector2(130, 44);pb.pressed.connect( func(): show_lesson(maxi(0, current - 1)));nh.add_child(pb)
	next_btn = Button.new();next_btn.text = "Next lesson";next_btn.custom_minimum_size = Vector2(160, 44);next_btn.pressed.connect( func(): show_lesson(mini(Lessons.LIST.size() - 1, current + 1)));nh.add_child(next_btn)

func open(lesson_id: = "") -> void :
	visible = true
	var i: = _first_open()
	for k in Lessons.LIST.size():
		if String(Lessons.LIST[k].id) == lesson_id: i = k
	show_lesson(i)

func close() -> void :
	visible = false;closed.emit()

# the drills a lesson offers: [[id, button text], ...]
static func drills_of(L: Dictionary) -> Array:
	if L.has("drills"): return L.drills
	return [[String(L.drill), "Sail this drill"]] if L.has("drill") else []

func index_of_drill(drill: String) -> int:
	for k in Lessons.LIST.size():
		for d in drills_of(Lessons.LIST[k]):
			if String(d[0]) == drill: return k
	return -1

func mark_done(lesson_id: String) -> void :
	if lesson_id == "" or progress.get(lesson_id, false): return
	progress[lesson_id] = true;progress_changed.emit()
	if visible: _refresh_list()

func _first_open() -> int:
	for k in Lessons.LIST.size():
		if not progress.get(String(Lessons.LIST[k].id), false): return k
	return 0

func _refresh_list() -> void :
	var done: = 0
	for k in Lessons.LIST.size():
		var L: Dictionary = Lessons.LIST[k]; var ok: bool = progress.get(String(L.id), false); var b: Button = list_btns[k]
		if ok: done += 1
		b.text = ("%d.  %s" % [k + 1, L.title]) + ("   - done" if ok else "")
		b.add_theme_color_override("font_color", T.ACC if k == current else (T.GOOD if ok else T.TXT))
		b.add_theme_stylebox_override("normal", T.box(Color("24394b") if k == current else Color("15222e"), 6, T.ACC if k == current else T.LINE, 1, 8))
	count.text = "%d of %d lessons done" % [done, Lessons.LIST.size()]

func show_lesson(i: int) -> void :
	current = clampi(i, 0, Lessons.LIST.size() - 1);q_index = 0;q_right = 0;asking = false
	var L: Dictionary = Lessons.LIST[current]
	kicker.text = ("%s  -  lesson %d of %d" % [L.group, current + 1, Lessons.LIST.size()]).to_upper()
	title.text = L.title;body.text = L.text
	diagram.set_scene(L.get("scene", {}))
	next_btn.disabled = current >= Lessons.LIST.size() - 1
	_refresh_list();_show_action()

func _clear_act() -> void :
	for c in act.get_children(): c.queue_free()

func _show_action() -> void :
	_clear_act()
	var L: Dictionary = Lessons.LIST[current]; var quiz: Array = L.get("quiz", [])
	body.visible = not (asking and q_index < quiz.size())   # the questions need the room; the lesson text comes back after them
	if quiz.size() > 0 and not asking and q_index == 0:
		# first the lesson and its picture; the questions come when asked for
		var tb: = Button.new();tb.text = "Test yourself  (%d question%s)" % [quiz.size(), "" if quiz.size() == 1 else "s"];tb.custom_minimum_size = Vector2(280, 50);tb.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN;T.primary(tb)
		var ih: = HBoxContainer.new();ih.add_theme_constant_override("separation", 10);act.add_child(ih)
		tb.pressed.connect( func(): asking = true;_show_action());ih.add_child(tb);tb.grab_focus.call_deferred()
		for d in drills_of(L):
			var sk: = Button.new();sk.text = "Go straight to the drill" if not L.has("drills") else String(d[1]);sk.custom_minimum_size = Vector2(230, 50);sk.pressed.connect( func(): start_drill.emit(String(d[0]), String(L.id)));ih.add_child(sk)
		return
	if q_index < quiz.size(): _show_question(quiz[q_index], quiz.size());return
	if quiz.size() > 0:
		act.add_child(T.label("You got %d of %d right." % [q_right, quiz.size()] + ("" if q_right == quiz.size() else "  Read the explanations again and have another go any time."), 15, T.GOOD if q_right == quiz.size() else T.WARN, true))
		if not L.has("drill"): mark_done(L.id)
		var rb: = Button.new();rb.text = "Ask me again";rb.custom_minimum_size = Vector2(150, 40);rb.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
		rb.pressed.connect( func(): q_index = 0;q_right = 0;asking = true;_show_action());act.add_child(rb)
	if L.has("drill"):
		var dl: = T.label(L.get("drill_note", "Now try it on the water."), 14, T.DIM);dl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;dl.custom_minimum_size = Vector2(800, 0);act.add_child(dl)
		var db: = Button.new();db.text = "Sail this drill";db.custom_minimum_size = Vector2(220, 50);db.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN;T.primary(db)
		db.pressed.connect( func(): start_drill.emit(String(L.drill), String(L.id)));act.add_child(db);db.grab_focus.call_deferred()
	elif quiz.size() == 0:
		mark_done(L.id)

func _show_question(q: Dictionary, n: int) -> void :
	var ql: = T.label("Question %d of %d:  %s" % [q_index + 1, n, q.q], 16, T.TXT, true);ql.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;ql.custom_minimum_size = Vector2(800, 0);act.add_child(ql)
	if q.has("scene"): diagram.set_scene(q.scene)
	var opts: Array = q.options; var btns: Array = []
	var why: = T.label("", 15, T.TXT);why.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;why.custom_minimum_size = Vector2(800, 0)
	var cont: = Button.new();cont.text = "Continue";cont.custom_minimum_size = Vector2(160, 42);cont.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN;cont.visible = false;T.primary(cont)
	cont.pressed.connect( func(): q_index += 1;diagram.set_scene(Lessons.LIST[current].get("scene", {}));_show_action())
	for k in opts.size():
		var b: = Button.new();b.text = opts[k];b.alignment = HORIZONTAL_ALIGNMENT_LEFT;b.custom_minimum_size = Vector2(800, 40);act.add_child(b);btns.append(b)
		b.pressed.connect( func():
			if cont.visible: return
			var right: bool = k == int(q.answer)
			if right: q_right += 1
			for j in btns.size():
				var bj: Button = btns[j]; bj.focus_mode = Control.FOCUS_NONE
				var colr: Color = T.GOOD if j == int(q.answer) else (T.BAD if j == k else T.LINE)
				bj.add_theme_stylebox_override("normal", T.box(Color("15222e"), 8, colr, 2, 9));bj.add_theme_stylebox_override("hover", T.box(Color("15222e"), 8, colr, 2, 9))
			why.text = ("Right.  " if right else "Not quite.  ") + String(q.why);why.add_theme_color_override("font_color", T.GOOD if right else T.WARN)
			cont.visible = true;cont.grab_focus.call_deferred())
	act.add_child(why);act.add_child(cont)
	if btns.size() > 0: (btns[0] as Button).grab_focus.call_deferred()
