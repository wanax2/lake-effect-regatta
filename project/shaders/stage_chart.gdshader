// The chart laid flat as the "water" of the tilted tactics view: the same colours as shaders/tactics_chart.gdshader.
shader_type spatial;
render_mode unshaded, cull_disabled;
uniform sampler2D chart : filter_linear, repeat_disable;
void fragment() {
	vec4 c = texture(chart, UV);
	bool water = c.a > 0.5;      // the map marks land with alpha 0
	vec3 sea = mix(vec3(0.44, 0.69, 0.82), vec3(0.23, 0.50, 0.68), smoothstep(0.50, 0.95, c.r));
	vec3 land = c.rgb;
	ALBEDO = pow(water ? sea : land, vec3(2.2));
}
