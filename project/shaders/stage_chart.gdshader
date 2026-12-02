// The chart laid flat as the "water" of the tilted tactics view: the same colours as shaders/tactics_chart.gdshader.
shader_type spatial;
render_mode unshaded, cull_disabled;
uniform sampler2D chart : filter_linear, repeat_disable;
void fragment() {
	vec4 c = texture(chart, UV);
	float lo = min(c.r, min(c.g, c.b));
	bool water = c.b > c.r + 0.03 || lo > 0.9;
	vec3 sea = mix(vec3(0.44, 0.69, 0.82), vec3(0.23, 0.50, 0.68), smoothstep(0.50, 0.95, c.r));
	vec3 land = c.rgb * vec3(0.93, 0.95, 0.90);
	ALBEDO = pow(water ? sea : land, vec3(2.2));
}
