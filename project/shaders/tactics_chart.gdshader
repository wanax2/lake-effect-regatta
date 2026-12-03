// The chart under the tactics view: land as charted, water as a plain blue that deepens with the depth bands,
// so sails, wind arrows and tracks stand out on it (the chart's own deep water is nearly white).
shader_type canvas_item;
void fragment() {
	vec4 c = texture(TEXTURE, UV);
	bool water = c.a > 0.5;      // the map marks land with alpha 0
	vec3 sea = mix(vec3(0.44, 0.69, 0.82), vec3(0.23, 0.50, 0.68), smoothstep(0.50, 0.95, c.r));
	vec3 land = c.rgb;
	COLOR = vec4(water ? sea : land, 1.0);
}
