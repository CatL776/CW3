from pathlib import Path
root = Path('/workspaces/CW3/cw3')

(root / 'cw3/renderer.hpp').write_text(r'''#ifndef CW3_RENDERER_HPP
#define CW3_RENDERER_HPP

#include <glad/glad.h>
#include <support/program.hpp>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "mesh.hpp"
#include "runconfig.hpp"

class Camera;

class GpuTexture2D final
{
	public:
		GpuTexture2D() = default;
		~GpuTexture2D();
		GpuTexture2D( GpuTexture2D const& ) = delete;
		GpuTexture2D& operator=( GpuTexture2D const& ) = delete;
		void load( std::string const& aPath );
		void bind( unsigned aUnit ) const;
		bool loaded() const noexcept { return mTexture != 0; }

	private:
		GLuint mTexture = 0;
};

struct GpuMeshPart
{
	GLuint indexBuffer = 0;
	GLsizei indexCount = 0;
	MeshMaterial material;
	std::string diffuseTexturePath;
	std::shared_ptr<GpuTexture2D> texture;
};

struct RenderInstance
{
	std::size_t extraObjectIndex = 0;
	Mat44f model;
	Mat33f normal;
};

class GpuMesh final
{
	public:
		explicit GpuMesh( MeshData const& );
		~GpuMesh();
		GpuMesh( GpuMesh const& ) = delete;
		GpuMesh& operator=( GpuMesh const& ) = delete;
		std::vector<GpuMeshPart> const& parts() const noexcept { return mParts; }
		void drawPart( GpuMeshPart const& ) const;

	private:
		void release() noexcept;
		GLuint mVao = 0, mVertices = 0;
		std::vector<GpuMeshPart> mParts;
};

class BasicRenderer final
{
	public:
		explicit BasicRenderer( RuntimeConfig const& );
		void draw( Camera const& ) const;

	private:
		void draw_mesh_( GpuMesh const&, Mat44f const&, Mat33f const&, Camera const& ) const;
		void set_material_( GpuMeshPart const& ) const;

		RuntimeConfig mConfig;
		ShaderProgram mProgram;
		GpuMesh mBaseScene;
		std::vector<std::unique_ptr<GpuMesh>> mExtraObjects;
		std::vector<RenderInstance> mInstances;
		GLint mWorldToClip = -1;
		GLint mWorld = -1;
		GLint mNormalMatrix = -1;
		GLint mDiffuseTexture = -1;
		GLint mHasTexture = -1;
		GLint mCameraPosition = -1;
		GLint mSceneAmbient = -1;
		GLint mSunDirection = -1;
		GLint mSunColor = -1;
		GLint mMaterialAmbient = -1;
		GLint mMaterialDiffuse = -1;
		GLint mMaterialSpecular = -1;
		GLint mMaterialShininess = -1;
};

#endif // CW3_RENDERER_HPP
''', encoding='utf-8')

(root / 'cw3/renderer.cpp').write_text(r'''#include "renderer.hpp"

#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <print>
#include <type_traits>

#include <stb_image.h>
#include <support/checkpoint.hpp>
#include <support/error.hpp>

#include <vmlib/transform3d.hpp>

#include "camera.hpp"

GpuMesh::GpuMesh( MeshData const& aMesh )
{
	static_assert(std::is_standard_layout_v<MeshVertex>);
	if( aMesh.indices.empty() || aMesh.parts.empty() )
		throw Error("Invalid mesh: empty index or material-part data");
	try
	{
		// 1.6：共享顶点缓冲只上传一次，每个材质部分拥有自己的索引缓冲。
		glGenVertexArrays(1, &mVao);
		glGenBuffers(1, &mVertices);
		glBindVertexArray(mVao);
		glBindBuffer(GL_ARRAY_BUFFER, mVertices);
		glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(aMesh.vertices.size() * sizeof(MeshVertex)), aMesh.vertices.data(), GL_STATIC_DRAW);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void const*>(offsetof(MeshVertex, position)));
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void const*>(offsetof(MeshVertex, normal)));
		glEnableVertexAttribArray(2);
		glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void const*>(offsetof(MeshVertex, texcoord)));
		std::unordered_map<std::string, std::shared_ptr<GpuTexture2D>> textureCache;
		for( auto const& part : aMesh.parts )
		{
			if( part.indices.empty() || part.indices.size() > std::size_t(std::numeric_limits<GLsizei>::max()) )
				throw Error("Invalid material-part index count");
			GpuMeshPart gpuPart;
			gpuPart.indexCount = static_cast<GLsizei>(part.indices.size());
			gpuPart.material = part.material;
			gpuPart.diffuseTexturePath = part.diffuseTexturePath;
			glGenBuffers(1, &gpuPart.indexBuffer);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpuPart.indexBuffer);
			glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(part.indices.size() * sizeof(std::uint32_t)), part.indices.data(), GL_STATIC_DRAW);
			if( !part.diffuseTexturePath.empty() )
			{
				auto const found = textureCache.find(part.diffuseTexturePath);
				if( found != textureCache.end() )
					gpuPart.texture = found->second;
				else
				{
					gpuPart.texture = std::make_shared<GpuTexture2D>();
					gpuPart.texture->load(part.diffuseTexturePath);
					textureCache.emplace(part.diffuseTexturePath, gpuPart.texture);
				}
			}
			mParts.emplace_back(std::move(gpuPart));
		}
		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		OGL_CHECKPOINT_ALWAYS();
	}
	catch( ... )
	{
		release();
		throw;
	}
	std::print("Loaded mesh: {} vertices, {} triangles, {} material parts\n", aMesh.vertices.size(), aMesh.indices.size()/3, mParts.size());
}

GpuMesh::~GpuMesh()
{
	// 1.6：先释放每个材质部分的索引缓冲，再释放共享顶点缓冲。
	release();
}

void GpuMesh::release() noexcept
{
	for( auto& part : mParts )
		if( part.indexBuffer ) glDeleteBuffers(1, &part.indexBuffer);
	if( mVao ) glDeleteVertexArrays(1, &mVao);
	if( mVertices ) glDeleteBuffers(1, &mVertices);
	mParts.clear();
	mVao = mVertices = 0;
}

void GpuMesh::drawPart( GpuMeshPart const& aPart ) const
{
	glBindVertexArray(mVao);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, aPart.indexBuffer);
	glDrawElements(GL_TRIANGLES, aPart.indexCount, GL_UNSIGNED_INT, nullptr);
	glBindVertexArray(0);
}

void GpuTexture2D::load( std::string const& aPath )
{
	if( aPath.empty() ) return;
	int width = 0, height = 0;
	stbi_set_flip_vertically_on_load(1);
	std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
		stbi_load(aPath.c_str(), &width, &height, nullptr, STBI_rgb_alpha), &stbi_image_free);
	if( !pixels || width <= 0 || height <= 0 )
		throw Error("Unable to load diffuse texture '{}': {}", aPath, stbi_failure_reason());
	glGenTextures(1, &mTexture);
	try
	{
		glBindTexture(GL_TEXTURE_2D, mTexture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.get());
		glGenerateMipmap(GL_TEXTURE_2D);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
		glBindTexture(GL_TEXTURE_2D, 0);
		OGL_CHECKPOINT_ALWAYS();
	}
	catch( ... )
	{
		if( mTexture ) glDeleteTextures(1, &mTexture);
		mTexture = 0;
		throw;
	}
	std::print("Loaded diffuse texture: {} ({}x{})\n", aPath, width, height);
}

GpuTexture2D::~GpuTexture2D()
{
	if( mTexture ) glDeleteTextures(1, &mTexture);
}

void GpuTexture2D::bind( unsigned aUnit ) const
{
	glActiveTexture(GL_TEXTURE0 + aUnit);
	glBindTexture(GL_TEXTURE_2D, mTexture);
}

BasicRenderer::BasicRenderer( RuntimeConfig const& aConfig )
	: mConfig(aConfig)
	, mProgram({
		{GL_VERTEX_SHADER, aConfig.scene.defaultVertShader},
		{GL_FRAGMENT_SHADER, aConfig.scene.defaultFragShader}
	})
	, mBaseScene(load_obj_mesh(aConfig.scene.baseSceneOBJ))
{
	// 1.6：每个 extraOBJ 在初始化阶段只加载一次，实例只保存其索引和变换。
	for( auto const& path : mConfig.scene.extraOBJ )
		mExtraObjects.emplace_back(std::make_unique<GpuMesh>(load_obj_mesh(path)));
	for( auto const& instance : mConfig.scene.instances )
		if( instance.extraObjectIndex >= mExtraObjects.size() )
			throw Error("Instance references extraObjectIndex {} but only {} extra objects were loaded", instance.extraObjectIndex, mExtraObjects.size());
	mInstances.reserve(mConfig.scene.instances.size());
	for( auto const& instance : mConfig.scene.instances )
	{
		// 1.6：实例模型和法线逆转置矩阵只在初始化时计算一次。
		Mat44f const model = make_translation(instance.position)
			* make_rotation_x(instance.rotationX)
			* make_rotation_y(instance.rotationY)
			* make_rotation_z(instance.rotationZ);
		Mat44f const normal44 = transpose(invert(model));
		mInstances.push_back(RenderInstance{instance.extraObjectIndex, model, mat44_to_mat33(normal44)});
	}

	auto uniform = [&]( char const* name )
	{
		GLint const location = glGetUniformLocation(mProgram.programId(), name);
		if( location < 0 ) throw Error("Default shader requires active uniform '{}'", name);
		return location;
	};
	mWorldToClip = uniform("uWorldToClip");
	mWorld = uniform("uWorld");
	mNormalMatrix = uniform("uNormalMatrix");
	mDiffuseTexture = uniform("uDiffuseTexture");
	mHasTexture = uniform("uHasTexture");
	mCameraPosition = uniform("uCameraPosition");
	mSceneAmbient = uniform("uSceneAmbient");
	mSunDirection = uniform("uSunDirection");
	mSunColor = uniform("uSunColor");
	mMaterialAmbient = uniform("uMaterialAmbient");
	mMaterialDiffuse = uniform("uMaterialDiffuse");
	mMaterialSpecular = uniform("uMaterialSpecular");
	mMaterialShininess = uniform("uMaterialShininess");
	float const sunLength = length(mConfig.scene.sunDirection);
	if( !std::isfinite(sunLength) || sunLength <= 0.f )
		throw Error("Scene sunDirection must be finite and non-zero");
	Vec3f const sunDirection = mConfig.scene.sunDirection / sunLength;
	glUseProgram(mProgram.programId());
	glUniform1i(mDiffuseTexture, 0);
	glUniform3f(mSceneAmbient, mConfig.scene.sceneAmbient.x, mConfig.scene.sceneAmbient.y, mConfig.scene.sceneAmbient.z);
	glUniform3f(mSunDirection, sunDirection.x, sunDirection.y, sunDirection.z);
	glUniform3f(mSunColor, mConfig.scene.sunColor.x, mConfig.scene.sunColor.y, mConfig.scene.sunColor.z);
	glUseProgram(0);
	OGL_CHECKPOINT_ALWAYS();
}

void BasicRenderer::set_material_( GpuMeshPart const& aPart ) const
{
	auto const& material = aPart.material;
	glUniform3f(mMaterialAmbient, material.ambient.x, material.ambient.y, material.ambient.z);
	glUniform3f(mMaterialDiffuse, material.diffuse.x, material.diffuse.y, material.diffuse.z);
	glUniform3f(mMaterialSpecular, material.specular.x, material.specular.y, material.specular.z);
	glUniform1f(mMaterialShininess, material.shininess);
	glUniform1i(mHasTexture, aPart.texture && aPart.texture->loaded() ? GL_TRUE : GL_FALSE);
	if( aPart.texture ) aPart.texture->bind(0);
}

void BasicRenderer::draw_mesh_( GpuMesh const& aMesh, Mat44f const& aModel, Mat33f const& aNormal, Camera const& aCamera ) const
{
	Mat44f const worldToClip = aCamera.projection() * aCamera.world_to_camera() * aModel;
	Mat44f const cameraToWorld = invert(aCamera.world_to_camera());
	Vec4f const cameraOrigin = cameraToWorld * Vec4f{0.f, 0.f, 0.f, 1.f};
	glUniformMatrix4fv(mWorldToClip, 1, GL_TRUE, worldToClip.data());
	glUniformMatrix4fv(mWorld, 1, GL_TRUE, aModel.data());
	glUniformMatrix3fv(mNormalMatrix, 1, GL_TRUE, aNormal.data());
	glUniform3f(mCameraPosition, cameraOrigin.x, cameraOrigin.y, cameraOrigin.z);
	for( auto const& part : aMesh.parts() )
	{
		set_material_(part);
		aMesh.drawPart(part);
	}
}

void BasicRenderer::draw( Camera const& aCamera ) const
{
	glUseProgram(mProgram.programId());
	// 1.6：基础地形用单位模型矩阵，额外对象用配置中的实例变换。
	Mat44f const identity = make_identity<Mat44f>();
	Mat33f const identityNormal = make_identity<Mat33f>();
	draw_mesh_(mBaseScene, identity, identityNormal, aCamera);
	for( auto const& instance : mInstances )
		draw_mesh_(*mExtraObjects[instance.extraObjectIndex], instance.model, instance.normal, aCamera);
	glUseProgram(0);
}
''', encoding='utf-8')

(root / 'assets/shaders/default.vert').write_text(r'''#version 430

layout(location = 0) in vec3 iPosition;
layout(location = 1) in vec3 iNormal;
layout(location = 2) in vec2 iTexCoord;

uniform mat4 uWorldToClip;
uniform mat4 uWorld;
uniform mat3 uNormalMatrix;
out vec2 vTexCoord;
out vec3 vWorldPosition;
out vec3 vWorldNormal;

void main()
{
	// 1.6：模型矩阵变换位置，逆转置法线矩阵变换法线。
	vTexCoord = iTexCoord;
	vWorldPosition = (uWorld * vec4(iPosition, 1.0)).xyz;
	vWorldNormal = normalize(uNormalMatrix * iNormal);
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
	const vec3 texel = uHasTexture ? texture(uDiffuseTexture, vTexCoord).rgb : vec3(1.0);
	const vec3 normal = normalize(vWorldNormal);
	const vec3 light = normalize(uSunDirection);
	const vec3 view = normalize(uCameraPosition - vWorldPosition);
	const float nDotL = max(dot(normal, light), 0.0);
	vec3 color = uSceneAmbient * uMaterialAmbient * texel;
	if( nDotL > 0.0 )
	{
		// 1.6：每个 OBJ 材质部分使用自己的颜色和 shininess。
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

print('Wrote 1.6 renderer and shaders')

