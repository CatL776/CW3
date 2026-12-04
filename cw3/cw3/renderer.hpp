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
		GLint mPointLightCount = -1;
		GLint mPointLightPosition = -1;
		GLint mPointLightColor = -1;
};

#endif
