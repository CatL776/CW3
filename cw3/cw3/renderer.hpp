#ifndef CW3_RENDERER_HPP
#define CW3_RENDERER_HPP

#include <glad/glad.h>

#include <array>
#include <support/program.hpp>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "mesh.hpp"
#include "environment.hpp"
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

struct LightingUniforms
{
	GLint worldToClip, world, normalMatrix, diffuseTexture, hasTexture, cameraPosition;
	GLint sceneAmbient, sunDirection, sunColor, materialAmbient, materialDiffuse, materialSpecular, materialShininess;
	GLint pointLightCount, pointLightPosition, pointLightColor;
	GLint nightWeight = -1;
};

class BasicRenderer final
{
	public:
		explicit BasicRenderer( RuntimeConfig const& );
		void update( float aSeconds, bool aPaused );
		void draw( Camera const& ) const;
		double hour() const noexcept { return mClock.hour(); }

	private:
		LightingUniforms uniforms_( GLuint aProgram, bool aReflective ) const;
		void upload_scene_( GLuint, LightingUniforms const& ) const;
		void draw_mesh_( GpuMesh const&, Mat44f const&, Mat33f const&, Mat44f const&, Vec3f, bool aCapture=false, bool aDynamic=false, bool aWater=false ) const;
        void draw_scene_( Mat44f const&, Mat44f const&, Vec3f, bool aCapture ) const;
        void capture_environment_() const;

		RuntimeConfig mConfig;
		ShaderProgram mProgram;
		GpuMesh mBaseScene;
		std::vector<std::unique_ptr<GpuMesh>> mExtraObjects;
		std::vector<RenderInstance> mInstances;
		std::unique_ptr<Environment> mEnvironment;
		std::unique_ptr<ShaderProgram> mReflectProgram;
		LightingUniforms mDefaultUniforms{};
		LightingUniforms mReflectUniforms{};
		std::unique_ptr<GpuMesh> mHut;
        Mat44f mHutModel=make_identity<Mat44f>();
        Mat33f mHutNormal=make_identity<Mat33f>();
        std::unique_ptr<DynamicCubemap> mDynamicCubemap;
        std::unique_ptr<ShaderProgram> mCaptureProgram, mDynamicProgram, mWaterProgram;
        LightingUniforms mCaptureUniforms{}, mDynamicUniforms{}, mWaterUniforms{};
        float mWaveTime=0.f;
        GLint mWaveTimeLocation=-1;
        DayNightClock mClock;
};

#endif
