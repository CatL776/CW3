#version 430

in vec3 vDirection;
uniform samplerCube uDaybox;
uniform samplerCube uNightbox;
uniform float uNightWeight;
layout(location = 0) out vec4 oColor;

void main()
{
	vec3 dayColor = texture(uDaybox, vDirection).rgb;
	vec3 nightColor = texture(uNightbox, vDirection).rgb;
	oColor = vec4(mix(dayColor, nightColor, uNightWeight), 1.0);
}
