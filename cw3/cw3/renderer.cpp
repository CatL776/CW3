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

	if( mConfig.features.skybox || mConfig.features.reflections || mConfig.features.dayNightCycle )
		mEnvironment = std::make_unique<Environment>(mConfig);
	mDefaultUniforms = uniforms_(mProgram.programId(), false);
	if( mConfig.features.reflections )
	{
		mReflectProgram = std::make_unique<ShaderProgram>(std::vector<ShaderProgram::ShaderSource>{
			{GL_VERTEX_SHADER, "assets/shaders/reflect.vert"}, {GL_FRAGMENT_SHADER, "assets/shaders/reflect.frag"}});
		mReflectUniforms = uniforms_(mReflectProgram->programId(), true);
	}
	upload_scene_(mProgram.programId(), mDefaultUniforms);
	if( mReflectProgram ) upload_scene_(mReflectProgram->programId(), mReflectUniforms);
	OGL_CHECKPOINT_ALWAYS();
}

LightingUniforms BasicRenderer::uniforms_( GLuint aProgram, bool aReflective ) const
{
	auto uniform = [&]( char const* name )
	{
		GLint const location = glGetUniformLocation(aProgram, name);
		if( location < 0 ) throw Error("Shader requires active uniform '{}'", name);
		return location;
	};
	LightingUniforms u{
		uniform("uWorldToClip"), uniform("uWorld"), uniform("uNormalMatrix"),
		uniform("uDiffuseTexture"), uniform("uHasTexture"), uniform("uCameraPosition"),
		uniform("uSceneAmbient"), uniform("uSunDirection"), uniform("uSunColor"),
		uniform("uMaterialAmbient"), uniform("uMaterialDiffuse"), uniform("uMaterialSpecular"), uniform("uMaterialShininess"),
		uniform("uPointLightCount"), uniform("uPointLightPosition[0]"), uniform("uPointLightColor[0]")
	};
	if( aReflective )
	{
		u.nightWeight = uniform("uNightWeight");
		glUseProgram(aProgram);
		glUniform1i(uniform("uDaybox"), 1);
		glUniform1i(uniform("uNightbox"), 2);
		glUseProgram(0);
	}
	return u;
}

void BasicRenderer::upload_scene_( GLuint aProgram, LightingUniforms const& u ) const
{
	std::array<Vec3f, 6> positions{}, colors{};
	GLsizei const count = static_cast<GLsizei>(std::min<std::size_t>(mConfig.scene.lights.size(), positions.size()));
	for( GLsizei i = 0; i < count; ++i )
	{
		auto const& light = mConfig.scene.lights[std::size_t(i)];
		for( std::size_t axis = 0; axis < 3; ++axis )
			if( !std::isfinite(light.position[axis]) || !std::isfinite(light.color[axis]) )
				throw Error("Point light {} has a non-finite position or color", i);
		positions[std::size_t(i)] = light.position;
		colors[std::size_t(i)] = light.color;
	}
	float const sunLength = length(mConfig.scene.sunDirection);
	if( !std::isfinite(sunLength) || sunLength <= 0.f ) throw Error("Scene sunDirection must be finite and non-zero");
	Vec3f const direction = mConfig.features.dayNightCycle ? mClock.sun_direction(mConfig.scene.sunDirection) : mConfig.scene.sunDirection/sunLength;
	float const intensity = mConfig.features.dayNightCycle ? mClock.sunlight() : 1.f;
	Vec3f const color = mConfig.scene.sunColor * intensity;
	glUseProgram(aProgram);
	glUniform1i(u.diffuseTexture, 0);
	glUniform3f(u.sceneAmbient, mConfig.scene.sceneAmbient.x, mConfig.scene.sceneAmbient.y, mConfig.scene.sceneAmbient.z);
	glUniform3f(u.sunDirection, direction.x, direction.y, direction.z);
	glUniform3f(u.sunColor, color.x, color.y, color.z);
	glUniform1i(u.pointLightCount, count);
	if( count > 0 )
	{
		glUniform3fv(u.pointLightPosition, count, positions[0].data());
		glUniform3fv(u.pointLightColor, count, colors[0].data());
	}
	if( u.nightWeight >= 0 ) glUniform1f(u.nightWeight, mConfig.features.dayNightCycle ? DayNightClock::night_weight(mClock.hour()) : 0.f);
	glUseProgram(0);
}

void BasicRenderer::update( float aSeconds, bool aPaused )
{
	if( !mConfig.features.dayNightCycle || aPaused ) return;
	mClock.advance(aSeconds, false);
	// 2.3：逐帧只更新太阳和混合系数，静态材质、环境光及点光源无需重复上传。
	Vec3f const direction = mClock.sun_direction(mConfig.scene.sunDirection);
	Vec3f const color = mConfig.scene.sunColor * mClock.sunlight();
	float const weight = DayNightClock::night_weight(mClock.hour());
	auto upload = [&]( GLuint program, LightingUniforms const& u )
	{
		glUseProgram(program);
		glUniform3f(u.sunDirection, direction.x, direction.y, direction.z);
		glUniform3f(u.sunColor, color.x, color.y, color.z);
		if( u.nightWeight >= 0 ) glUniform1f(u.nightWeight, weight);
	};
	upload(mProgram.programId(), mDefaultUniforms);
	if( mReflectProgram ) upload(mReflectProgram->programId(), mReflectUniforms);
	glUseProgram(0);
}

void BasicRenderer::draw_mesh_( GpuMesh const& aMesh, Mat44f const& aModel, Mat33f const& aNormal,
	Mat44f const& aViewProjection, Vec3f aCameraPosition ) const
{
	Mat44f const worldToClip = aViewProjection * aModel;
	for( auto const& part : aMesh.parts() )
	{
		// 2.2：功能开关与 illum=8 同时满足时，才选择反射着色器。
		bool const reflective = mReflectProgram && part.material.illum == 8;
		GLuint const program = reflective ? mReflectProgram->programId() : mProgram.programId();
		auto const& u = reflective ? mReflectUniforms : mDefaultUniforms;
		glUseProgram(program);
		glUniformMatrix4fv(u.worldToClip, 1, GL_TRUE, worldToClip.data());
		glUniformMatrix4fv(u.world, 1, GL_TRUE, aModel.data());
		glUniformMatrix3fv(u.normalMatrix, 1, GL_TRUE, aNormal.data());
		glUniform3f(u.cameraPosition, aCameraPosition.x, aCameraPosition.y, aCameraPosition.z);
		auto const& material = part.material;
		glUniform3f(u.materialAmbient, material.ambient.x, material.ambient.y, material.ambient.z);
		glUniform3f(u.materialDiffuse, material.diffuse.x, material.diffuse.y, material.diffuse.z);
		glUniform3f(u.materialSpecular, material.specular.x, material.specular.y, material.specular.z);
		glUniform1f(u.materialShininess, material.shininess);
		glUniform1i(u.hasTexture, part.texture && part.texture->loaded() ? GL_TRUE : GL_FALSE);
		if( part.texture ) part.texture->bind(0);
		aMesh.drawPart(part);
	}
}

void BasicRenderer::draw( Camera const& aCamera ) const
{
	if( mEnvironment ) mEnvironment->bind();
	Mat44f const view = aCamera.world_to_camera();
	Mat44f const viewProjection = aCamera.projection() * view;
	Vec4f const origin = invert(view) * Vec4f{0.f, 0.f, 0.f, 1.f};
	Vec3f const cameraPosition{origin.x, origin.y, origin.z};
	draw_mesh_(mBaseScene, make_identity<Mat44f>(), make_identity<Mat33f>(), viewProjection, cameraPosition);
	for( auto const& instance : mInstances )
		draw_mesh_(*mExtraObjects[instance.extraObjectIndex], instance.model, instance.normal, viewProjection, cameraPosition);
	if( mEnvironment && mConfig.features.skybox )
		mEnvironment->draw_sky(aCamera, mConfig.features.dayNightCycle ? DayNightClock::night_weight(mClock.hour()) : 0.f);
	glUseProgram(0);
}
