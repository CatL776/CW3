from pathlib import Path
root = Path('/workspaces/CW3/cw3')

mesh_hpp = root / 'cw3/mesh.hpp'
s = mesh_hpp.read_text()
s = s.replace('''struct MeshData
{
	std::vector<MeshVertex> vertices;''', '''struct MeshMaterial
{
	Vec3f ambient{0.f, 0.f, 0.f};
	Vec3f diffuse{1.f, 1.f, 1.f};
	Vec3f specular{0.f, 0.f, 0.f};
	float shininess = 1.f;
};

struct MeshData
{
	std::vector<MeshVertex> vertices;''')
s = s.replace('''	std::string diffuseTexturePath;
};''', '''	std::string diffuseTexturePath;
	MeshMaterial material;
};''')
mesh_hpp.write_text(s)

mesh_cpp = root / 'cw3/mesh.cpp'
s = mesh_cpp.read_text()
start = s.index('\tfor( auto const& material : result.materials )\n\t{')
end = s.index('\tif( !mesh.diffuseTexturePath.empty() && result.attributes.texcoords.empty() )', start)
s = s[:start] + '''	int firstMaterial = -1;
	for( auto const& shape : result.shapes )
	{
		for( auto const materialId : shape.mesh.material_ids )
		{
			if( materialId < 0 ) continue;
			if( std::size_t(materialId) >= result.materials.size() )
				throw Error("OBJ '{}' contains an out-of-range material index", aPath);
			firstMaterial = materialId;
			break;
		}
		if( firstMaterial >= 0 ) break;
	}
	if( firstMaterial < 0 && !result.materials.empty() ) firstMaterial = 0;
	if( firstMaterial >= 0 )
	{
		auto const& source = result.materials[std::size_t(firstMaterial)];
		auto toVec3 = []( rapidobj::Float3 const& aValue )
		{
			return Vec3f{aValue[0], aValue[1], aValue[2]};
		};
		mesh.material.ambient = toVec3(source.ambient);
		mesh.material.diffuse = toVec3(source.diffuse);
		mesh.material.specular = toVec3(source.specular);
		mesh.material.shininess = source.shininess;
		if( !source.diffuse_texname.empty() )
			mesh.diffuseTexturePath = (std::filesystem::path(aPath).parent_path() / source.diffuse_texname).lexically_normal().string();
	}
	// 1.5：漫反射、环境、镜面颜色和高光指数来自 OBJ 使用的 MTL 材质。
	for( auto const* channel : {&mesh.material.ambient, &mesh.material.diffuse, &mesh.material.specular} )
		for( std::size_t axis = 0; axis < 3; ++axis )
			if( !std::isfinite((*channel)[axis]) )
				throw Error("OBJ '{}' contains a non-finite material color", aPath);
	if( !std::isfinite(mesh.material.shininess) || mesh.material.shininess < 0.f )
		throw Error("OBJ '{}' contains an invalid material shininess", aPath);

''' + s[end:]
mesh_cpp.write_text(s)

renderer_hpp = root / 'cw3/renderer.hpp'
s = renderer_hpp.read_text()
s = s.replace('''		std::string const& diffuseTexturePath() const noexcept { return mDiffuseTexturePath; }

	private:''', '''		std::string const& diffuseTexturePath() const noexcept { return mDiffuseTexturePath; }
		MeshMaterial const& material() const noexcept { return mMaterial; }

	private:''')
s = s.replace('''		std::string mDiffuseTexturePath;
};''', '''		std::string mDiffuseTexturePath;
		MeshMaterial mMaterial;
};''')
s = s.replace('''		GLint mHasTexture = -1;''', '''		GLint mHasTexture = -1;
		GLint mCameraPosition = -1;''')
renderer_hpp.write_text(s)

renderer_cpp = root / 'cw3/renderer.cpp'
s = renderer_cpp.read_text()
s = s.replace('#include <cstddef>', '#include <cstddef>\n#include <cmath>')
s = s.replace('''GpuMesh::GpuMesh( MeshData const& aMesh )
	: mDiffuseTexturePath(aMesh.diffuseTexturePath)''', '''GpuMesh::GpuMesh( MeshData const& aMesh )
	: mDiffuseTexturePath(aMesh.diffuseTexturePath)
	, mMaterial(aMesh.material)''')
s = s.replace('''	mHasTexture = glGetUniformLocation(mProgram.programId(), "uHasTexture");
	if( mDiffuseTexture < 0 || mHasTexture < 0 )
		throw Error("Default shader requires active texture uniforms");
	OGL_CHECKPOINT_ALWAYS();
	// 1.4：纹理只在初始化时读取和上传，逐帧渲染不再执行文件 I/O。
	mBaseTexture.load(mBaseScene.diffuseTexturePath());''', '''	mHasTexture = glGetUniformLocation(mProgram.programId(), "uHasTexture");
	mCameraPosition = glGetUniformLocation(mProgram.programId(), "uCameraPosition");
	if( mDiffuseTexture < 0 || mHasTexture < 0 || mCameraPosition < 0 )
		throw Error("Default shader requires active texture and camera uniforms");
	float const sunLength = length(aConfig.scene.sunDirection);
	if( !std::isfinite(sunLength) || sunLength <= 0.f )
		throw Error("Scene sunDirection must be finite and non-zero");
	Vec3f const sunDirection = aConfig.scene.sunDirection / sunLength;
	glUseProgram(mProgram.programId());
	// 1.5：场景光照和材质参数作为 uniform 上传，不复制进每个顶点。
	glUniform3f(glGetUniformLocation(mProgram.programId(), "uSceneAmbient"), aConfig.scene.sceneAmbient.x, aConfig.scene.sceneAmbient.y, aConfig.scene.sceneAmbient.z);
	glUniform3f(glGetUniformLocation(mProgram.programId(), "uSunDirection"), sunDirection.x, sunDirection.y, sunDirection.z);
	glUniform3f(glGetUniformLocation(mProgram.programId(), "uSunColor"), aConfig.scene.sunColor.x, aConfig.scene.sunColor.y, aConfig.scene.sunColor.z);
	auto const& material = mBaseScene.material();
	glUniform3f(glGetUniformLocation(mProgram.programId(), "uMaterialAmbient"), material.ambient.x, material.ambient.y, material.ambient.z);
	glUniform3f(glGetUniformLocation(mProgram.programId(), "uMaterialDiffuse"), material.diffuse.x, material.diffuse.y, material.diffuse.z);
	glUniform3f(glGetUniformLocation(mProgram.programId(), "uMaterialSpecular"), material.specular.x, material.specular.y, material.specular.z);
	glUniform1f(glGetUniformLocation(mProgram.programId(), "uMaterialShininess"), material.shininess);
	glUniform1i(mDiffuseTexture, 0);
	glUniform1i(mHasTexture, GLint(mBaseTexture.loaded()));
	glUseProgram(0);
	OGL_CHECKPOINT_ALWAYS();
	// 1.4：纹理只在初始化时读取和上传，逐帧渲染不再执行文件 I/O。
	mBaseTexture.load(mBaseScene.diffuseTexturePath());
	glUseProgram(mProgram.programId());
	glUniform1i(mHasTexture, mBaseTexture.loaded() ? GL_TRUE : GL_FALSE);
	glUseProgram(0);
	OGL_CHECKPOINT_ALWAYS();''')
s = s.replace('''	// 1.4：默认着色器只采样漫反射纹理，此阶段不叠加光照。
	mBaseTexture.bind(0);
	glUniform1i(mDiffuseTexture, 0);
	glUniform1i(mHasTexture, mBaseTexture.loaded() ? GL_TRUE : GL_FALSE);
	mBaseScene.draw();''', '''	// 1.5：Blinn-Phong 的视线方向需要当前相机的世界空间位置。
	Mat44f const cameraToWorld = invert(aCamera.world_to_camera());
	Vec4f const cameraOrigin = cameraToWorld * Vec4f{0.f, 0.f, 0.f, 1.f};
	glUniform3f(mCameraPosition, cameraOrigin.x, cameraOrigin.y, cameraOrigin.z);
	// 1.4/1.5：纹理参与漫反射和环境项，光照在片元着色器中计算。
	mBaseTexture.bind(0);
	mBaseScene.draw();''')
renderer_cpp.write_text(s)

(root / 'assets/shaders/default.vert').write_text(r'''#version 430

layout(location = 0) in vec3 iPosition;
layout(location = 1) in vec3 iNormal;
layout(location = 2) in vec2 iTexCoord;

uniform mat4 uWorldToClip;
out vec2 vTexCoord;
out vec3 vWorldPosition;
out vec3 vWorldNormal;

void main()
{
	// 1.4：将 OBJ 的 UV 插值到片元，用于查找正射影像颜色。
	vTexCoord = iTexCoord;
	// 1.5：传递世界位置和法线，在片元阶段计算 Blinn-Phong 光照。
	vWorldPosition = iPosition;
	vWorldNormal = iNormal;
	gl_Position = uWorldToClip * vec4(iPosition, 1.0);
}
''', encoding='utf-8')

(root / 'assets/shaders/default.frag').write_text(r'''#version 430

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
layout(location = 0) out vec4 oColor;

void main()
{
	// 1.5：材质 Ka 与场景环境光相乘，map_Kd 同时调制环境和漫反射项。
const vec3 texel = uHasTexture ? texture(uDiffuseTexture, vTexCoord).rgb : vec3(1.0);
const vec3 normal = normalize(vWorldNormal);
const vec3 light = normalize(uSunDirection);
const vec3 view = normalize(uCameraPosition - vWorldPosition);
const float nDotL = max(dot(normal, light), 0.0);
	vec3 color = uSceneAmbient * uMaterialAmbient * texel;
	if( nDotL > 0.0 )
	{
		// 1.5：修正项只让朝向光源的表面产生高光，漫反射和镜面共用 sunColor。
		const vec3 halfVector = light + view;
		const float halfLengthSquared = dot(halfVector, halfVector);
		float specular = 0.0;
		if( halfLengthSquared > 0.0 )
			specular = pow(max(dot(normal, halfVector * inversesqrt(halfLengthSquared)), 0.0), uMaterialShininess);
		const vec3 diffuse = uMaterialDiffuse * texel * nDotL;
		color += uSunColor * (diffuse + uMaterialSpecular * specular);
	}
	oColor = vec4(color, 1.0);
}
''', encoding='utf-8')

print('Added 1.5 material and lighting data; updated renderer uniforms and shaders')

