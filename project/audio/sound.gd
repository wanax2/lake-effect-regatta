extends Node




const RATE: = 22050
var beds: = {}
var shots: = {}
var pool: Array = []
var ratchet_t: = 0.0
var thunder_t: = 20.0
var pending: Array = []
var rng: = RandomNumberGenerator.new()

func _ready() -> void :
	process_mode = Node.PROCESS_MODE_ALWAYS
	for b in ["Ambient", "Effects"]:
		if AudioServer.get_bus_index(b) < 0:
			AudioServer.add_bus(); var i: = AudioServer.bus_count - 1;AudioServer.set_bus_name(i, b);AudioServer.set_bus_send(i, "Master")
	rng.seed = 7

	_bed("wind", _noise(3.0, 0.1, 0.02, 0.0), 400.0)
	_bed("water", _noise(2.6, 0.35, 0.04, 0.0), 600.0)
	_bed("wash", _noise(2.2, 0.55, 0.15, 0.0), 800.0)
	_bed("luff", _noise(1.6, 0.3, 0.03, 11.0), 500.0)
	_bed("rig", _tone_noise(2.0, 900.0), 900.0)
	_bed("rain", _noise(2.4, 0.85, 0.35, 0.0), 1000.0)
	shots["horn"] = _horn(0.7, 370.0);shots["horn_long"] = _horn(1.6, 370.0);shots["fog"] = _horn(2.4, 150.0)
	shots["slap"] = _burst(0.3, 0.25, 9.0);shots["click"] = _burst(0.03, 0.9, 60.0);shots["thunder"] = _burst(5.0, 0.03, 0.9)
	shots["blip"] = _sine(0.18, 880.0);shots["bump"] = _burst(0.3, 0.06, 12.0)
	for i in 10:
		var p: = AudioStreamPlayer.new();p.bus = "Effects";add_child(p);pool.append(p)

func _wav(data: PackedFloat32Array, loop: bool) -> AudioStreamWAV:
	var bytes: = PackedByteArray();bytes.resize(data.size() * 2)
	for i in data.size(): bytes.encode_s16(i * 2, int(clampf(data[i], -1.0, 1.0) * 32000.0))
	var w: = AudioStreamWAV.new();w.format = AudioStreamWAV.FORMAT_16_BITS;w.mix_rate = RATE;w.stereo = false;w.data = bytes
	if loop: w.loop_mode = AudioStreamWAV.LOOP_FORWARD;w.loop_begin = 0;w.loop_end = data.size()
	return w

func _noise(secs: float, lp: float, hp: float, flutter_hz: float) -> AudioStreamWAV:
	var n: = int(secs * RATE); var d: = PackedFloat32Array();d.resize(n)
	var a: = 0.0; var b: = 0.0; var peak: = 0.001
	for i in n + 2000:
		var x: = rng.randf() * 2.0 - 1.0
		a += (x - a) * lp;b += (a - b) * hp
		var y: = a - b
		if flutter_hz > 0.0: y *= 0.35 + 0.65 * absf(sin(PI * flutter_hz * float(i) / RATE))
		if i >= 2000: d[i - 2000] = y;peak = maxf(peak, absf(y))
	var fade: = 600
	for i in fade:
		var k: = float(i) / fade;d[i] = d[i] * k + d[n - fade + i] * (1.0 - k)
	d.resize(n - fade)
	for i in d.size(): d[i] = d[i] / peak * 0.8
	return _wav(d, true)

func _tone_noise(secs: float, hz: float) -> AudioStreamWAV:
	var n: = int(secs * RATE); var d: = PackedFloat32Array();d.resize(n)
	for i in n:
		var t: = float(i) / RATE
		d[i] = 0.3 * (sin(TAU * hz * t) + 0.7 * sin(TAU * hz * 1.007 * t + 1.0) + 0.5 * sin(TAU * hz * 1.5 * t)) * (0.6 + 0.4 * sin(TAU * 1.5 * t))
	return _wav(d, true)

func _horn(secs: float, hz: float) -> AudioStreamWAV:
	var n: = int(secs * RATE); var d: = PackedFloat32Array();d.resize(n)
	for i in n:
		var t: = float(i) / RATE; var env: = minf(1.0, t * 30.0) * minf(1.0, (secs - t) * 12.0)
		var s: = 0.0
		for h in [1.0, 2.0, 3.0, 4.0, 5.0]: s += sin(TAU * hz * h * t) / h + 0.5 * sin(TAU * hz * 1.26 * h * t) / h
		d[i] = s * 0.22 * env
	return _wav(d, false)

func _sine(secs: float, hz: float) -> AudioStreamWAV:
	var n: = int(secs * RATE); var d: = PackedFloat32Array();d.resize(n)
	for i in n:
		var t: = float(i) / RATE;d[i] = sin(TAU * hz * t) * 0.5 * minf(1.0, t * 200.0) * exp( - t * 14.0)
	return _wav(d, false)

func _burst(secs: float, lp: float, decay: float) -> AudioStreamWAV:
	var n: = int(secs * RATE); var d: = PackedFloat32Array();d.resize(n); var a: = 0.0; var peak: = 0.001
	for i in n:
		var t: = float(i) / RATE;a += (rng.randf() * 2.0 - 1.0 - a) * lp
		d[i] = a * exp( - t * decay) * minf(1.0, t * 400.0);peak = maxf(peak, absf(d[i]))
	for i in n: d[i] = d[i] / peak * 0.85
	return _wav(d, false)

func _bed(bed_name: String, stream: AudioStreamWAV, base_hz: float) -> void :
	var p: = AudioStreamPlayer.new();p.stream = stream;p.bus = "Ambient";p.volume_db = -80.0;p.set_meta("base", base_hz);add_child(p);beds[bed_name] = p

func _set_bed(bed_name: String, level: float, hz: float, dt: float) -> void :
	var p: AudioStreamPlayer = beds[bed_name]
	var cur: = db_to_linear(p.volume_db);cur = lerpf(cur, level, clampf(dt * 5.0, 0.0, 1.0))
	p.volume_db = linear_to_db(maxf(cur, 0.0001))
	if hz > 0.0: p.pitch_scale = clampf(hz / float(p.get_meta("base")), 0.4, 2.5)
	if cur > 0.002 and not p.playing: p.play(rng.randf() * 1.0)
	elif cur <= 0.002 and p.playing: p.stop()

func play(shot: String, vol: = 1.0, pitch: = 1.0, delay: = 0.0) -> void :
	if delay > 0.0: pending.append([delay, shot, vol, pitch]);return
	if not shots.has(shot): return
	for p in pool:
		if not p.playing:
			p.stream = shots[shot];p.volume_db = linear_to_db(maxf(vol, 0.001));p.pitch_scale = pitch;p.play();return

func set_volumes(master: float, ambient: float, effects: float) -> void :
	AudioServer.set_bus_volume_db(0, linear_to_db(maxf(master, 0.0001)));AudioServer.set_bus_mute(0, master <= 0.001)
	AudioServer.set_bus_volume_db(AudioServer.get_bus_index("Ambient"), linear_to_db(maxf(ambient, 0.0001)))
	AudioServer.set_bus_volume_db(AudioServer.get_bus_index("Effects"), linear_to_db(maxf(effects, 0.0001)))


func event(type: String, flag: bool) -> void :
	match type:
		"horn": play("horn_long" if flag else "horn")
		"mark": play("blip", 0.8, 1.0);play("blip", 0.7, 1.5, 0.16)
		"finish", "recall": play("horn")
		"whistle": play("blip", 0.5, 2.7);Input.start_joy_vibration(0, 0.3, 0.1, 0.15)
		"bump": play("bump", 0.9);Input.start_joy_vibration(0, 0.6, 0.6, 0.25)
		"shoal": play("blip", 0.4, 1.8)

func silence(dt: float) -> void :
	for b in beds: _set_bed(b, 0.0, 0.0, dt)


func update(a: Dictionary, dt: float) -> void :
	if a.is_empty(): silence(dt);return
	_set_bed("wind", float(a.wind), float(a.wind_f), dt);_set_bed("water", float(a.water), 600.0, dt)
	_set_bed("wash", float(a.wash), float(a.wash_f), dt);_set_bed("luff", float(a.luff), 500.0, dt)
	_set_bed("rig", float(a.rig) * 0.25, float(a.rig_f), dt);_set_bed("rain", float(a.rain) * 0.6, 1000.0, dt)
	if float(a.slap) > 0.0: play("slap", float(a.slap) * 0.5, rng.randf_range(0.8, 1.2))
	if a.fog_horn: play("fog", 0.35)
	var rate: float = a.ratchet
	if rate > 0.0:
		ratchet_t -= dt
		if ratchet_t <= 0.0: ratchet_t = 1.0 / rate;play("click", 0.35, rng.randf_range(0.9, 1.15))

	if float(a.squall) > 0.35:
		thunder_t -= dt
		if thunder_t <= 0.0: thunder_t = rng.randf_range(9.0, 26.0);thunder(rng.randf_range(1500.0, 9000.0))

func thunder(distance_m: float) -> void :
	play("thunder", clampf(1.15 - distance_m / 16000.0, 0.12, 1.0), rng.randf_range(0.7, 1.0), distance_m / 343.0)

func _process(dt: float) -> void :
	var i: = 0
	while i < pending.size():
		pending[i][0] -= dt
		if pending[i][0] <= 0.0:
			var q: Array = pending[i];pending.remove_at(i);play(q[1], q[2], q[3])
		else: i += 1
