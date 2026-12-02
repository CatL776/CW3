from pathlib import Path
root = Path('/workspaces/CW3/cw3')

hpp = root / 'cw3/renderer.hpp'
s = hpp.read_text()
s = s.replace('#include <glad/glad.h>', '#include <glad/glad.h>\n\n#include <array>')
s = s.replace('''		GLint mMaterialShininess = -1;
};''', '''		GLint mMaterialShininess = -1;
		GLint mPointLightCount = -1;
		GLint mPointLightPosition = -1;
		GLint mPointLightColor = -1;
};''')
hpp.write_text(s)

cpp = root / 'cw3/renderer.cpp'
s = cpp.read_text()
needle = '''	mMaterialShininess = uniform("uMaterialShininess");
	float const sunLength = length(mConfig.scene.sunDirection);'''
replacement = '''	mMaterialShininess = uniform("uMaterialShininess");
	mPointLightCount = uniform("uPointLightCount");
	mPointLightPosition = uniform("uPointLightPosition[0]");
	mPointLightColor = uniform("uPointLightColor[0]");
	// 1.7：只上传规范允许的前六个点光源，其余定义不会参与渲染。
	std::array<Vec3f, 6> pointPositions{};
	std::array<Vec3f, 6> pointColors{};
	GLsizei const pointCount = static_cast<GLsizei>(std::min<std::size_t>(mConfig.scene.lights.size(), pointPositions.size()));
	for( GLsizei i = 0; i < pointCount; ++i )
	{
		auto const& light = mConfig.scene.lights[std::size_t(i)];
		for( std::size_t axis = 0; axis < 3; ++axis )
			if( !std::isfinite(light.position[axis]) || !std::isfinite(light.color[axis]) )
				throw Error("Point light {} has a non-finite position or color", i);
		pointPositions[std::size_t(i)] = light.position;
		pointColors[std::size_t(i)] = light.color;
	}
	float const sunLength = length(mConfig.scene.sunDirection);'''
assert s.count(needle) == 1
s = s.replace(needle, replacement)
s = s.replace('''	glUniform3f(mSunColor, mConfig.scene.sunColor.x, mConfig.scene.sunColor.y, mConfig.scene.sunColor.z);
	glUseProgram(0);''', '''	glUniform3f(mSunColor, mConfig.scene.sunColor.x, mConfig.scene.sunColor.y, mConfig.scene.sunColor.z);
	glUniform1i(mPointLightCount, pointCount);
	if( pointCount > 0 )
	{
		glUniform3fv(mPointLightPosition, pointCount, pointPositions[0].data());
		glUniform3fv(mPointLightColor, pointCount, pointColors[0].data());
	}
	glUseProgram(0);''')
cpp.write_text(s)

frag = root / 'assets/shaders/default.frag'
s = frag.read_text()
s = s.replace('''uniform float uMaterialShininess;
layout(location = 0) out vec4 oColor;''', '''uniform float uMaterialShininess;
uniform int uPointLightCount;
uniform vec3 uPointLightPosition[6];
uniform vec3 uPointLightColor[6];
layout(location = 0) out vec4 oColor;''')
s = s.replace('''		color += uSunColor * (diffuse + uMaterialSpecular * specular);
	}
	oColor = vec4(color, 1.0);''', '''		color += uSunColor * (diffuse + uMaterialSpecular * specular);
	}
	// 1.7：点光源的漫反射与镜面共用光色，并按到片元距离平方衰减。
	for( int i = 0; i < uPointLightCount; ++i )
	{
		vec3 const toLight = uPointLightPosition[i] - vWorldPosition;
		float const distanceSquared = dot(toLight, toLight);
		if( distanceSquared > 1e-8 )
		{
			vec3 const pointDirection = toLight * inversesqrt(distanceSquared);
			float const pointNdotL = max(dot(normal, pointDirection), 0.0);
			if( pointNdotL > 0.0 )
			{
				vec3 const halfVector = pointDirection + view;
				float const halfLengthSquared = dot(halfVector, halfVector);
				float pointSpecular = 0.0;
				if( halfLengthSquared > 0.0 )
					pointSpecular = pow(max(dot(normal, halfVector * inversesqrt(halfLengthSquared)), 0.0), uMaterialShininess);
				vec3 const pointDiffuse = uMaterialDiffuse * texel * pointNdotL;
				color += uPointLightColor[i] * (pointDiffuse + uMaterialSpecular * pointSpecular) / distanceSquared;
			}
		}
	}
	oColor = vec4(color, 1.0);''')
frag.write_text(s)

print('Added up to six inverse-square point lights')

