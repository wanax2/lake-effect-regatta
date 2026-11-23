extends Control



const T: = preload("res://ui/theme.gd")
signal picked(id)
signal closed

var items: Array = []
var groups: Array = []
var shown: Array = []
var cur_id = null
var cur_group: = ""
var search: LineEdit
var glist: ItemList
var ilist: ItemList
var title: Label
var count: Label

func _init() -> void :
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);visible = false;mouse_filter = Control.MOUSE_FILTER_STOP
	var dim: = ColorRect.new();dim.color = Color(0.01, 0.03, 0.05, 0.6);dim.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);add_child(dim)
	dim.gui_input.connect( func(ev): if ev is InputEventMouseButton and ev.pressed: close())
	var center: = CenterContainer.new();center.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);center.mouse_filter = Control.MOUSE_FILTER_IGNORE;add_child(center)
	var panel: = PanelContainer.new();panel.add_theme_stylebox_override("panel", T.box(Color("0b1722f6"), 14, T.LINE, 1, 20));center.add_child(panel)
	var v: = VBoxContainer.new();v.add_theme_constant_override("separation", 10);panel.add_child(v)
	var top: = HBoxContainer.new();top.add_theme_constant_override("separation", 14);v.add_child(top)
	title = T.label("", 22, T.TXT, true);title.custom_minimum_size = Vector2(250, 0);top.add_child(title)
	search = LineEdit.new();search.placeholder_text = "Type to search...";search.size_flags_horizontal = Control.SIZE_EXPAND_FILL;search.clear_button_enabled = true
	search.add_theme_font_size_override("font_size", 17);search.add_theme_stylebox_override("focus", T.box(Color("1a2a38"), 6, T.ACC, 2, 6));top.add_child(search)
	search.text_changed.connect( func(_t): _fill());search.text_submitted.connect( func(_t): _choose_selected());search.gui_input.connect(_search_key)
	var xb: = Button.new();xb.text = "Cancel";xb.pressed.connect(close);top.add_child(xb)
	var h: = HBoxContainer.new();h.add_theme_constant_override("separation", 12);v.add_child(h)
	glist = _list(Vector2(250, 560));h.add_child(glist)
	ilist = _list(Vector2(600, 560));h.add_child(ilist)
	glist.item_selected.connect( func(i): cur_group = String(glist.get_item_metadata(i));search.text = "";_fill())
	ilist.item_clicked.connect( func(i, _p, btn): if btn == MOUSE_BUTTON_LEFT: _choose(i))
	ilist.item_activated.connect(_choose)
	glist.focus_neighbor_right = glist.get_path_to(ilist);ilist.focus_neighbor_left = ilist.get_path_to(glist)
	count = T.label("", 12, T.DIM);v.add_child(count)

func _list(sz: Vector2) -> ItemList:
	var l: = ItemList.new();l.custom_minimum_size = sz;l.allow_reselect = true;l.add_theme_font_size_override("font_size", 15)
	l.add_theme_stylebox_override("panel", T.box(Color("101e2ae0"), 8, T.LINE, 1, 6));l.add_theme_stylebox_override("focus", T.box(Color(0, 0, 0, 0), 8, T.ACC, 1, 6))
	l.add_theme_stylebox_override("selected", T.box(Color(T.ACC, 0.3), 5));l.add_theme_stylebox_override("selected_focus", T.box(Color(T.ACC, 0.55), 5))
	l.add_theme_stylebox_override("hovered", T.box(Color("ffffff14"), 5));l.add_theme_stylebox_override("cursor", StyleBoxEmpty.new());l.add_theme_stylebox_override("cursor_unfocused", StyleBoxEmpty.new())
	l.add_theme_color_override("font_color", T.TXT);l.add_theme_color_override("font_selected_color", Color.WHITE);l.add_theme_color_override("font_hovered_color", Color.WHITE)
	l.add_theme_constant_override("v_separation", 7)
	return l

func open(heading: String, item_list: Array, group_order: Array, current) -> void :
	title.text = heading;items = item_list;groups = group_order;cur_id = current;cur_group = ""
	for it in items:
		if str(it.id) == str(current): cur_group = it.group
	search.text = ""
	glist.clear();glist.add_item("All  (%d)" % items.size());glist.set_item_metadata(0, "")
	for g in groups:
		var n: = 0
		for it in items:
			if it.group == g: n += 1
		if n == 0: continue
		glist.add_item("%s  (%d)" % [g, n]);glist.set_item_metadata(glist.item_count - 1, g)
		if g == cur_group: glist.select(glist.item_count - 1)
	if cur_group == "": glist.select(0)
	glist.ensure_current_is_visible()
	visible = true;_fill();search.grab_focus()

func close() -> void :
	if not visible: return
	visible = false;closed.emit()

func _fill() -> void :
	var words: = search.text.strip_edges().to_lower().split(" ", false)
	var first: Array = []; var rest: Array = []
	for it in items:
		if words.is_empty():
			if cur_group == "" or it.group == cur_group: rest.append(it)
			continue
		var hay: = ("%s %s %s" % [it.name, it.sub, it.group]).to_lower(); var ok: = true
		for w in words:
			if not hay.contains(w): ok = false;break
		if not ok: continue
		if String(it.name).to_lower().begins_with(words[0]): first.append(it)
		else: rest.append(it)
	shown = first + rest
	var wide: bool = not words.is_empty() or cur_group == ""
	if not words.is_empty(): glist.deselect_all()
	else:
		for i in glist.item_count:
			if String(glist.get_item_metadata(i)) == cur_group: glist.select(i)
	ilist.clear()
	for it in shown:
		var s: = String(it.name)
		if String(it.sub) != "": s += "   -   " + String(it.sub)
		if wide: s += "     (" + String(it.group) + ")"
		ilist.add_item(s)
		if str(it.id) == str(cur_id): ilist.select(ilist.item_count - 1)
	if not words.is_empty() and ilist.item_count > 0: ilist.select(0)
	if ilist.is_anything_selected(): ilist.ensure_current_is_visible.call_deferred()
	count.text = ("%d of %d match" % [shown.size(), items.size()] if not words.is_empty() else "%d shown" % shown.size()) + "   -   type to search, arrows to move, Enter to choose, Esc to cancel"

func _search_key(ev: InputEvent) -> void :
	if ilist.item_count == 0: return
	var step: = 0
	if ev.is_action_pressed("ui_down", true): step = 1
	elif ev.is_action_pressed("ui_up", true): step = -1
	elif ev.is_action_pressed("ui_page_down", true): step = 12
	elif ev.is_action_pressed("ui_page_up", true): step = -12
	if step == 0: return
	var sel: = ilist.get_selected_items(); var i: = clampi((sel[0] if sel.size() > 0 else -1) + step, 0, ilist.item_count - 1)
	ilist.select(i);ilist.ensure_current_is_visible();search.accept_event()

func _choose_selected() -> void :
	var sel: = ilist.get_selected_items()
	if sel.size() > 0: _choose(sel[0])
	elif ilist.item_count > 0: _choose(0)

func _choose(i: int) -> void :
	if i < 0 or i >= shown.size(): return
	var id = shown[i].id
	visible = false;closed.emit();picked.emit(id)

func _input(ev: InputEvent) -> void :
	if not visible: return
	if ev.is_action_pressed("ui_cancel"): close();get_viewport().set_input_as_handled()
	elif ev is InputEventKey and ev.pressed and ev.unicode >= 32 and not search.has_focus():
		search.grab_focus();search.text += char(ev.unicode);search.caret_column = search.text.length();_fill();get_viewport().set_input_as_handled()
