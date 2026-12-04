#include "renderer.hpp"

#include <algorithm>
#include <array>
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
		//The vertex buffer is shared and uploaded only once, while each material section has its own index buffer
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
			
			//Delegate management of the index buffer to a member container. This ensures that 'release()' can fully reclaim the resource even if a texture loading error occurs.
			mParts.emplace_back();
			auto& gpuPart = mParts.back();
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
	//First release the index buffer for each material section, then release the shared vertex buffer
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
	//Each 'extraOBJ' is loaded only once during the initialization phase; instances store only their index and transformation
	for( auto const& path : mConfig.scene.extraOBJ )
		mExtraObjects.emplace_back(std::make_unique<GpuMesh>(load_obj_mesh(path)));
	for( auto const& instance : mConfig.scene.instances )
		if( instance.extraObjectIndex >= mExtraObjects.size() )
			throw Error("Instance references extraObjectIndex {} but only {} extra objects were loaded", instance.extraObjectIndex, mExtraObjects.size());
	mInstances.reserve(mConfig.scene.instances.size());
	for( auto const& instance : mConfig.scene.instances )
	{
		//The instance model matrix and the inverse transpose of the normal matrix are calculated only once, during initialization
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
	mPointLightCount = uniform("uPointLightCount");
	mPointLightPosition = uniform("uPointLightPosition[0]");
	mPointLightColor = uniform("uPointLightColor[0]");

	//Only the first six point light sources permitted by the specification are uploaded; any additional definitions will not be included in the rendering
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
	float const sunLength = length(mConfig.scene.sunDirection);
	bool const sunDisabled = dot(mConfig.scene.sunColor, mConfig.scene.sunColor) == 0.f;
	if( !std::isfinite(sunLength) || (sunLength <= 0.f && !sunDisabled) )
		throw Error("Scene sunDirection must be finite and non-zero when sunlight is enabled");

	//When the sun's color value is zero, the zero direction is permitted
	Vec3f const sunDirection = sunLength > 0.f ? mConfig.scene.sunDirection / sunLength : Vec3f{0.f, 1.f, 0.f};
	glUseProgram(mProgram.programId());
	glUniform1i(mDiffuseTexture, 0);
	glUniform3f(mSceneAmbient, mConfig.scene.sceneAmbient.x, mConfig.scene.sceneAmbient.y, mConfig.scene.sceneAmbient.z);
	glUniform3f(mSunDirection, sunDirection.x, sunDirection.y, sunDirection.z);
	glUniform3f(mSunColor, mConfig.scene.sunColor.x, mConfig.scene.sunColor.y, mConfig.scene.sunColor.z);
	glUniform1i(mPointLightCount, pointCount);
	if( pointCount > 0 )
	{
		glUniform3fv(mPointLightPosition, pointCount, pointPositions[0].data());
		glUniform3fv(mPointLightColor, pointCount, pointColors[0].data());
	}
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
	//Use unit model matrices for the base terrain, and instance transformations from the configuration for additional objects
	Mat44f const identity = make_identity<Mat44f>();
	Mat33f const identityNormal = make_identity<Mat33f>();
	draw_mesh_(mBaseScene, identity, identityNormal, aCamera);
	for( auto const& instance : mInstances )
		draw_mesh_(*mExtraObjects[instance.extraObjectIndex], instance.model, instance.normal, aCamera);
	glUseProgram(0);
}
