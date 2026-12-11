#version 430

in vec2 vTexCoord;
in vec3 vWorldPosition;
in vec3 vWorldNormal;
uniform sampler2D uDiffuseTexture;
uniform bool uHasTexture;
uniform vec3 uSceneAmbient;
uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uCameraPosition;
uniform vec3 uMaterialAmbient;
uniform vec3 uMaterialDiffuse;
uniform vec3 uMaterialSpecular;
uniform float uMaterialShininess;
uniform int uPointLightCount;
uniform vec3 uPointLightPosition[6];
uniform vec3 uPointLightColor[6];
uniform samplerCube uDaybox;
uniform samplerCube uNightbox;
uniform float uNightWeight;
uniform float uWaveTime;
layout(location = 0) out vec4 oColor;

const float kPi = 3.14159265358979323846;

void main()
{
	const vec3 texel = uHasTexture ? texture(uDiffuseTexture, vTexCoord).rgb : vec3(1.0);
	const vec3 normal = normalize(vWorldNormal);
	const vec3 light = normalize(uSunDirection);
	const vec3 view = normalize(uCameraPosition - vWorldPosition);
	const float nDotL = max(dot(normal, light), 0.0);

	//Correction Blinn–Phong
	//The model's specular coefficient is (Ns+2)/8, and the specular component is no longer multiplied by N*l

	const float specularNormalization = (uMaterialShininess + 2.0) / 8.0;
	vec3 color = uSceneAmbient * uMaterialAmbient * texel;
	if( nDotL > 0.0 )
	{
		//Each OBJ material section uses its own color and shininess
		const vec3 halfVector = light + view;
		const float halfLengthSquared = dot(halfVector, halfVector);
		float specular = 0.0;
		if( halfLengthSquared > 0.0 )
			specular = pow(max(dot(normal, halfVector * inversesqrt(halfLengthSquared)), 0.0), uMaterialShininess);
		const vec3 diffuse = uMaterialDiffuse * texel * nDotL / kPi;
		color += uSunColor * (diffuse + uMaterialSpecular * specularNormalization * specular);
	}

	//For a point light source, both diffuse and specular reflections share the same light color, and the intensity attenuates according to the square of the distance to the fragment
	for( int i = 0; i < uPointLightCount; ++i )
	{
		const vec3 toLight = uPointLightPosition[i] - vWorldPosition;
		const float distanceSquared = dot(toLight, toLight);
		//Only a distance of zero is excluded. For any positive distance, the intensity follows an inverse-square decay; therefore, light sources at close range cannot simply be ignored
		if( distanceSquared > 0.0 )
		{
			const vec3 pointDirection = toLight * inversesqrt(distanceSquared);
			const float pointNdotL = max(dot(normal, pointDirection), 0.0);
			if( pointNdotL > 0.0 )
			{
				const vec3 halfVector = pointDirection + view;
				const float halfLengthSquared = dot(halfVector, halfVector);
				float pointSpecular = 0.0;
				if( halfLengthSquared > 0.0 )
					pointSpecular = pow(max(dot(normal, halfVector * inversesqrt(halfLengthSquared)), 0.0), uMaterialShininess);
				const vec3 pointDiffuse = uMaterialDiffuse * texel * pointNdotL / kPi;
				color += uPointLightColor[i] * (pointDiffuse + uMaterialSpecular * specularNormalization * pointSpecular) / distanceSquared;
			}
		}
	}

    //Elevation derived from the primary water surface in the original OBJ (-0.9695)
	//Land areas are excluded by combining the upward-facing normal vectors with the blue-green color values ​​from the original aerial imagery
    float level = 1.0-smoothstep(0.0002,0.003,abs(vWorldPosition.y+0.9695));
    float waterFlat = smoothstep(0.96,0.995,normal.y);
    float waterColor = smoothstep(0.0,0.012,texel.b-texel.r)
        * smoothstep(0.0,0.008,texel.g-texel.r)
        * smoothstep(-0.006,0.003,texel.b-0.82*texel.g);
    float mask = level*waterFlat*waterColor;
    if( mask > 0.0 )
    {
        //Two sets of small-scale ripple disturbances affect the reflection direction; the Fresnel effect enhances brightness at grazing angles while preserving the original surface texture of the water
        vec2 p=vWorldPosition.xz;

        //Use screen-space derivatives to attenuate high-frequency ripples in the distance, preventing the appearance of jagged, striped artifacts on the water surface
        float footprint=max(fwidth(dot(p,vec2(1.8,0.7))),fwidth(dot(p,vec2(-3.1,2.7))));
        float rippleVisibility=1.0-smoothstep(0.25,1.2,footprint);
        vec3 wave=normalize(normal+rippleVisibility*vec3(
            0.035*cos(dot(p,vec2(1.8,0.7))+uWaveTime*1.1)+0.015*cos(dot(p,vec2(-3.1,2.7))-uWaveTime*0.8),
            0.0,0.030*sin(dot(p,vec2(0.6,2.1))-uWaveTime*0.9)));
        vec3 reflected=reflect(-view,wave);
        vec3 environment=mix(texture(uDaybox,reflected).rgb,texture(uNightbox,reflected).rgb,uNightWeight);
        float fresnel=0.04+0.96*pow(1.0-clamp(dot(wave,view),0.0,1.0),5.0);
        float strength=mask*(0.08+0.30*fresnel);
        color=mix(color,environment,strength);
    }
    oColor = vec4(color, 1.0);
}
