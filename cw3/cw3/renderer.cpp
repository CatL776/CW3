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
#include "custom_model.hpp"
#include <filesystem>
#include <numbers>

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

	if( mConfig.features.skybox || mConfig.features.reflections || mConfig.features.dayNightCycle || mConfig.features.waterReflections )
		mEnvironment = std::make_unique<Environment>(mConfig);
	mDefaultUniforms = uniforms_(mProgram.programId(), false);
	if( mConfig.features.reflections )
	{
		mReflectProgram = std::make_unique<ShaderProgram>(std::vector<ShaderProgram::ShaderSource>{
			{GL_VERTEX_SHADER, "assets/shaders/reflect.vert"}, {GL_FRAGMENT_SHADER, "assets/shaders/reflect.frag"}});
		mReflectUniforms = uniforms_(mReflectProgram->programId(), true);
	}

    if( mConfig.features.customModel )
    {
        mHut=std::make_unique<GpuMesh>(hut::create());
        auto const& p=mConfig.scene.customModel;
        mHutModel=make_translation(p.position)*make_rotation_x(p.rotationX)*make_rotation_y(p.rotationY)*make_rotation_z(p.rotationZ);
        mHutNormal=mat44_to_mat33(transpose(invert(mHutModel)));
    }
    auto program=[](char const* vert,char const* frag)
    {
        return std::make_unique<ShaderProgram>(std::vector<ShaderProgram::ShaderSource>{
            {GL_VERTEX_SHADER,vert},{GL_FRAGMENT_SHADER,frag}});
    };
    if( mConfig.features.dynamicReflections && !mInstances.empty() )
    {
        mDynamicCubemap=std::make_unique<DynamicCubemap>();
        mCaptureProgram=program("assets/shaders/drawCubemap.vert","assets/shaders/drawCubemap.frag");
        mCaptureUniforms=uniforms_(mCaptureProgram->programId(),false);
        mDynamicProgram=program("assets/shaders/dynamicReflect.vert","assets/shaders/dynamicReflect.frag");
        mDynamicUniforms=uniforms_(mDynamicProgram->programId(),false);
        glUseProgram(mDynamicProgram->programId());
        glUniform1i(glGetUniformLocation(mDynamicProgram->programId(),"uDynamicbox"),3);
        glUseProgram(0);
    }

    //Sea surface recognition parameters apply only to the specified terrain. Test planes and additional models will not be treated as water surfaces
    if( mConfig.features.waterReflections && std::filesystem::path(mConfig.scene.baseSceneOBJ).filename()=="parlahti.obj" )
    {
        mWaterProgram=program("assets/shaders/water.vert","assets/shaders/water.frag");
        mWaterUniforms=uniforms_(mWaterProgram->programId(),true);

        //The uniform location for the wave-time parameter is queried only once, avoiding redundant lookups in every frame
        mWaveTimeLocation=glGetUniformLocation(mWaterProgram->programId(),"uWaveTime");
        if( mWaveTimeLocation<0 ) throw Error("Water shader requires uWaveTime");
    }
	upload_scene_(mProgram.programId(), mDefaultUniforms);
	if( mReflectProgram ) upload_scene_(mReflectProgram->programId(), mReflectUniforms);
    if( mCaptureProgram ) upload_scene_(mCaptureProgram->programId(),mCaptureUniforms);
    if( mDynamicProgram ) upload_scene_(mDynamicProgram->programId(),mDynamicUniforms);
    if( mWaterProgram ) upload_scene_(mWaterProgram->programId(),mWaterUniforms);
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
    //Only the first six point light sources permitted by the specification are uploaded; any additional definitions will not be included in the rendering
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
    //When the sun's color value is zero, the zero direction is permitted
	bool const sunDisabled = dot(mConfig.scene.sunColor, mConfig.scene.sunColor) == 0.f;
    if( !std::isfinite(sunLength) || (sunLength <= 0.f && !sunDisabled) )
        throw Error("Scene sunDirection must be finite and non-zero when sunlight is enabled");

    //Retains the zero-sun-direction handling established in version 1.0, maintaining compatibility for scenes that rely solely on ambient and point-source lighting
    Vec3f const reference = sunLength > 0.f ? mConfig.scene.sunDirection/sunLength : Vec3f{0.f,1.f,0.f};
	Vec3f const direction = mConfig.features.dayNightCycle ? mClock.sun_direction(reference) : reference;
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
    if( !std::isfinite(aSeconds) || aSeconds<0.f ) throw Error("Frame delta must be finite and non-negative");
    if( !aPaused ) mWaveTime=std::fmod(mWaveTime+aSeconds,120.f);
    if( mWaterProgram )
    {
        glUseProgram(mWaterProgram->programId());
        glUniform1f(mWaveTimeLocation,mWaveTime);
        glUseProgram(0);
    }
    if( !mConfig.features.dayNightCycle || aPaused ) return;
	mClock.advance(aSeconds, false);

	//Update only the sun and blending coefficients on a per-frame basis; static materials, ambient light, and point lights do not need to be re-uploaded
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
    if( mCaptureProgram ) upload(mCaptureProgram->programId(),mCaptureUniforms);
    if( mDynamicProgram ) upload(mDynamicProgram->programId(),mDynamicUniforms);
    if( mWaterProgram ) upload(mWaterProgram->programId(),mWaterUniforms);
	glUseProgram(0);
}

void BasicRenderer::draw_mesh_( GpuMesh const& aMesh, Mat44f const& aModel, Mat33f const& aNormal,
	Mat44f const& aViewProjection, Vec3f aCameraPosition, bool aCapture, bool aDynamic, bool aWater ) const
{
	Mat44f const worldToClip = aViewProjection * aModel;
	for( auto const& part : aMesh.parts() )
	{
		//The reflection shader is selected only when both the feature switch and 'illum=8' are satisfied
		bool const reflective = mReflectProgram && part.material.illum == 8;
		bool const dynamic=aDynamic && mDynamicProgram && part.material.illum==8;
        auto const* shader=&mProgram;
        auto const* uniforms=&mDefaultUniforms;
        if( reflective ) { shader=mReflectProgram.get(); uniforms=&mReflectUniforms; }
        if( dynamic ) { shader=mDynamicProgram.get(); uniforms=&mDynamicUniforms; }
        if( aCapture ) { shader=mCaptureProgram.get(); uniforms=&mCaptureUniforms; }
        if( aWater && mWaterProgram ) { shader=mWaterProgram.get(); uniforms=&mWaterUniforms; }
        GLuint const program=shader->programId();
        auto const& u=*uniforms;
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

void BasicRenderer::draw_scene_( Mat44f const& view, Mat44f const& projection, Vec3f cameraPosition, bool capture ) const
{
    //Use unit model matrices for the base terrain, and instance transformations from the configuration for additional objects
    Mat44f const vp=projection*view;
    draw_mesh_(mBaseScene,make_identity<Mat44f>(),make_identity<Mat33f>(),vp,cameraPosition,capture,false,bool(mWaterProgram));
    for( std::size_t i=0; i<mInstances.size(); ++i )
    {
        //The six-sided capture skips the first instance to avoid including it in the reflection map, other instances are rendered as usual
        if( capture && i==0 ) continue;
        auto const& instance=mInstances[i];
        draw_mesh_(*mExtraObjects[instance.extraObjectIndex],instance.model,instance.normal,vp,cameraPosition,capture,!capture && i==0);
    }
    if( mHut ) draw_mesh_(*mHut,mHutModel,mHutNormal,vp,cameraPosition,capture);
    if( mEnvironment && mConfig.features.skybox )
        mEnvironment->draw_sky(view,projection,mConfig.features.dayNightCycle ? DayNightClock::night_weight(mClock.hour()) : 0.f);
}

void BasicRenderer::capture_environment_() const
{
    if( !mDynamicCubemap ) return;
    GLint viewport[4]{}, oldDraw=0, oldRead=0;
    glGetIntegerv(GL_VIEWPORT,viewport);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&oldDraw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&oldRead);

    //Unbind dynamic textures during the write phase
	//Capture using only the original lighting and the static sky, eliminating read-write feedback
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_CUBE_MAP,0);
    Vec3f const center=mConfig.scene.instances[0].position;
    Mat44f const projection=make_perspective_projection(std::numbers::pi_v<float>*.5f,1.f,.02f,std::max(1.f,mConfig.camera.farDist));
    glViewport(0,0,DynamicCubemap::resolution,DynamicCubemap::resolution);
    std::array<float,4> const clear{.2f,.2f,.2f,1.f};
    float const depth=1.f;
    for( unsigned face=0; face<6; ++face )
    {
        mDynamicCubemap->attach_face(face);
        glClearBufferfv(GL_COLOR,0,clear.data());
        glClearBufferfv(GL_DEPTH,0,&depth);
        draw_scene_(cubemap_view(center,face),projection,center,true);
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,GLuint(oldDraw));
    glBindFramebuffer(GL_READ_FRAMEBUFFER,GLuint(oldRead));
    glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
}

void BasicRenderer::draw( Camera const& aCamera ) const
{
    if( mEnvironment ) mEnvironment->bind();
    capture_environment_();
    if( mDynamicCubemap ) mDynamicCubemap->bind(3);
    if( mEnvironment ) mEnvironment->bind();
    Mat44f const view=aCamera.world_to_camera();
    Vec4f const origin=invert(view)*Vec4f{0.f,0.f,0.f,1.f};
    draw_scene_(view,aCamera.projection(),{origin.x,origin.y,origin.z},false);
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(0);
}
