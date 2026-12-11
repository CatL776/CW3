#ifndef CW3_ENVIRONMENT_HPP
#define CW3_ENVIRONMENT_HPP

#include <array>
#include <memory>
#include <string>

#include <glad/glad.h>
#include <support/program.hpp>
#include <vmlib/stdtypes.hpp>

#include "runconfig.hpp"

class Camera;

class DayNightClock final
{
	public:
		void advance( float aSeconds, bool aPaused );
		double hour() const noexcept { return mHour; }
		static float night_weight( double aHour ) noexcept;
		Vec3f sun_direction( Vec3f aReferenceDirection ) const;
		float sunlight() const noexcept;
	private:
		double mHour = 12.0;
};

class CubeMap final
{
	public:
		explicit CubeMap( std::array<std::string, 6> const& );
		~CubeMap();
		CubeMap( CubeMap const& ) = delete;
		CubeMap& operator=( CubeMap const& ) = delete;
		void bind( unsigned aUnit ) const;
	private:
		GLuint mTexture = 0;
};

//The off-screen cubemap has its own color attachments and depth buffer, and does not modify the static sky cubemap
class DynamicCubemap final
{
    public:
        static constexpr GLsizei resolution = 256;
        DynamicCubemap();
        ~DynamicCubemap();
        DynamicCubemap( DynamicCubemap const& ) = delete;
        DynamicCubemap& operator=( DynamicCubemap const& ) = delete;
        void attach_face( unsigned ) const;
        void bind( unsigned ) const;
    private:
        GLuint mTexture=0, mFramebuffer=0, mDepth=0;
};
Mat44f cubemap_view( Vec3f aCenter, unsigned aFace );

class Environment final
{
	public:
		explicit Environment( RuntimeConfig const& );
		~Environment();
		Environment( Environment const& ) = delete;
		Environment& operator=( Environment const& ) = delete;
		void bind() const;
		void draw_sky( Camera const&, float aNightWeight ) const;
        void draw_sky( Mat44f aView, Mat44f const& aProjection, float aNightWeight ) const;
	private:
		CubeMap mDay;
		std::unique_ptr<CubeMap> mNight;
		std::unique_ptr<ShaderProgram> mSkyProgram;
		GLuint mSkyVao = 0;
		GLint mInverseViewProjection = -1;
		GLint mNightWeight = -1;
};

#endif
