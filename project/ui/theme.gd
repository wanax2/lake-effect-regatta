extends RefCounted


const PANEL: = Color("0b1722dc")
const PANEL2: = Color("0b1722b8")
const CARD: = Color("1d2f3ef2")
const LINE: = Color("2c4153")
const TXT: = Color("e9eef2")
const DIM: = Color("9fb0bd")
const ACC: = Color("f2a03d")
const BLUE: = Color("5aa9e6")
const BAD: = Color("e5484d")
const GOOD: = Color("3cc47c")
const WARN: = Color("f2c94c")
const INK: = Color("10202c")

static var font: Font
static var bold: Font

static func load_fonts(data_dir: String) -> void :
	font = ThemeDB.fallback_font;bold = ThemeDB.fallback_font
	for pair in [["ui.ttf", false], ["ui-bold.ttf", true]]:
		var p: String = data_dir.path_join("fonts").path_join(pair[0])
		if FileAccess.file_exists(p):
			var f: = FontFile.new();f.data = FileAccess.get_file_as_bytes(p)
			f.antialiasing = TextServer.FONT_ANTIALIASING_GRAY;f.hinting = TextServer.HINTING_LIGHT
			if pair[1]: bold = f
			else: font = f

static func box(col: Color, radius: = 8, border: = Color(0, 0, 0, 0), bw: = 0, pad: = 10) -> StyleBoxFlat:
	var s: = StyleBoxFlat.new();s.bg_color = col;s.set_corner_radius_all(radius)
	s.border_color = border;s.set_border_width_all(bw);s.set_content_margin_all(pad);s.anti_aliasing = true
	return s

static func make() -> Theme:
	var t: = Theme.new()
	t.default_font = font;t.default_font_size = 15
	t.set_stylebox("panel", "PanelContainer", box(PANEL, 14, LINE, 1, 22))
	t.set_stylebox("panel", "Panel", box(PANEL, 14, LINE, 1, 22))
	t.set_stylebox("panel", "TooltipPanel", box(Color("05090df0"), 6, LINE, 1, 8))
	for cls in ["Button", "OptionButton", "MenuButton"]:
		t.set_stylebox("normal", cls, box(Color("1a2a38"), 8, LINE, 1, 9))
		t.set_stylebox("hover", cls, box(Color("24394b"), 8, BLUE, 1, 9))
		t.set_stylebox("pressed", cls, box(ACC, 8, ACC, 1, 9))
		t.set_stylebox("disabled", cls, box(Color("15202a"), 8, Color("1d2b37"), 1, 9))
		t.set_stylebox("focus", cls, box(Color(0, 0, 0, 0), 8, ACC, 2, 9))
		t.set_color("font_color", cls, TXT);t.set_color("font_hover_color", cls, Color.WHITE)
		t.set_color("font_pressed_color", cls, INK);t.set_color("font_hover_pressed_color", cls, INK)
		t.set_color("font_disabled_color", cls, Color("5d6c78"));t.set_color("font_focus_color", cls, Color.WHITE)
	t.set_color("font_color", "Label", TXT)
	t.set_color("font_color", "CheckBox", TXT);t.set_color("font_hover_color", "CheckBox", Color.WHITE);t.set_color("font_pressed_color", "CheckBox", TXT)
	t.set_stylebox("focus", "CheckBox", box(Color(0, 0, 0, 0), 6, ACC, 2, 4))
	t.set_stylebox("normal", "CheckBox", box(Color(0, 0, 0, 0), 6, Color(0, 0, 0, 0), 0, 4))
	t.set_stylebox("hover", "CheckBox", box(Color("ffffff10"), 6, Color(0, 0, 0, 0), 0, 4))
	t.set_stylebox("pressed", "CheckBox", box(Color(0, 0, 0, 0), 6, Color(0, 0, 0, 0), 0, 4))
	t.set_stylebox("hover_pressed", "CheckBox", box(Color("ffffff10"), 6, Color(0, 0, 0, 0), 0, 4))
	var tr: = box(LINE, 4, Color(0, 0, 0, 0), 0, 0);tr.content_margin_top = 4;tr.content_margin_bottom = 4
	t.set_stylebox("slider", "HSlider", tr)
	var fill: = box(ACC, 4, Color(0, 0, 0, 0), 0, 0);t.set_stylebox("grabber_area", "HSlider", fill);t.set_stylebox("grabber_area_highlight", "HSlider", fill)
	t.set_stylebox("panel", "PopupMenu", box(Color("0f1c28fa"), 8, LINE, 1, 6))
	t.set_stylebox("hover", "PopupMenu", box(Color("24394b"), 4))
	t.set_color("font_color", "PopupMenu", TXT);t.set_color("font_hover_color", "PopupMenu", Color.WHITE);t.set_color("font_separator_color", "PopupMenu", ACC)
	t.set_font_size("font_separator_size", "PopupMenu", 13)
	t.set_stylebox("panel", "TabContainer", box(Color(0, 0, 0, 0), 0, Color(0, 0, 0, 0), 0, 6))
	t.set_stylebox("tab_selected", "TabContainer", box(ACC, 8, ACC, 1, 9));t.set_stylebox("tab_unselected", "TabContainer", box(Color("1a2a38"), 8, LINE, 1, 9))
	t.set_stylebox("tab_hovered", "TabContainer", box(Color("24394b"), 8, BLUE, 1, 9));t.set_stylebox("tab_focus", "TabContainer", box(Color(0, 0, 0, 0), 8, Color.WHITE, 2, 9))
	t.set_color("font_selected_color", "TabContainer", INK);t.set_color("font_unselected_color", "TabContainer", TXT);t.set_color("font_hovered_color", "TabContainer", Color.WHITE)
	t.set_constant("side_margin", "TabContainer", 0)
	t.set_stylebox("normal", "LineEdit", box(Color("1a2a38"), 6, LINE, 1, 6))
	t.set_stylebox("separator", "HSeparator", StyleBoxLine.new())
	(t.get_stylebox("separator", "HSeparator") as StyleBoxLine).color = LINE
	return t

static func label(text: String, size: = 15, col: = TXT, is_bold: = false) -> Label:
	var l: = Label.new();l.text = text;l.add_theme_font_size_override("font_size", size);l.add_theme_color_override("font_color", col)
	if is_bold: l.add_theme_font_override("font", bold)
	return l

static func primary(b: Button) -> void :
	b.add_theme_stylebox_override("normal", box(ACC, 8, ACC, 1, 9));b.add_theme_stylebox_override("hover", box(Color("ffb658"), 8, Color.WHITE, 1, 9))
	b.add_theme_color_override("font_color", INK);b.add_theme_color_override("font_hover_color", INK);b.add_theme_color_override("font_focus_color", INK)
	b.add_theme_stylebox_override("focus", box(Color(0, 0, 0, 0), 8, Color.WHITE, 2, 9));b.add_theme_font_override("font", bold)
