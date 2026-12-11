#include "environment.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <print>

#include <stb_image.h>
#include <support/checkpoint.hpp>
#include <support/error.hpp>

#include "camera.hpp"
#include <vmlib/transform3d.hpp>

void DayNightClock::advance( float aSeconds, bool aPaused )
{
	if( !std::isfinite(aSeconds) || aSeconds < 0.f )
		throw Error("Day/night delta time must be finite and non-negative");

	//30 seconds in real time correspond to 24 hours in the game; time does not accumulate while the game is paused
	if( !aPaused ) mHour = std::fmod(mHour + double(aSeconds) * (24.0/30.0), 24.0);
}

float DayNightClock::night_weight( double aHour ) noexcept
{
	double const h = std::fmod(std::fmod(aHour, 24.0) + 24.0, 24.0);

	//Daytime from 00:00 to 16:00, nighttime from 22:00 to 04:00, with a linear transition during the six-hour interval in between
	if( h >= 10.0 && h <= 16.0 ) return 0.f;
	if( h >= 22.0 || h <= 4.0 ) return 1.f;
	return float(h < 10.0 ? (10.0-h)/6.0 : (h-16.0)/6.0);
}

Vec3f DayNightClock::sun_direction( Vec3f aReferenceDirection ) const
{
	double const angle = (mHour - 6.0) * std::numbers::pi / 12.0;
	float const horizontalLength = std::hypot(aReferenceDirection.x, aReferenceDirection.z);
	Vec3f const east = horizontalLength > 0.f
		? Vec3f{aReferenceDirection.x/horizontalLength, 0.f, aReferenceDirection.z/horizontalLength}
		: Vec3f{1.f, 0.f, 0.f};
	float const horizontal = float(std::cos(angle));
	return Vec3f{east.x * horizontal, float(std::sin(angle)), east.z * horizontal};
}

float DayNightClock::sunlight() const noexcept
{
	double const altitude = std::sin((mHour - 6.0) * std::numbers::pi / 12.0);
	return float(std::max(0.0, altitude));
}

CubeMap::CubeMap( std::array<std::string, 6> const& aFaces )
{
	glGenTextures(1, &mTexture);
	try
	{
		glBindTexture(GL_TEXTURE_CUBE_MAP, mTexture);
		int faceSize = 0;
		
		//The six images are uploaded corresponding to the +X, -X, +Y, -Y, +Z, and -Z directions; the flip state used for 2D textures does not apply here
		stbi_set_flip_vertically_on_load(0);
		for( std::size_t face = 0; face < aFaces.size(); ++face )
		{
			int width = 0, height = 0;
			std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
				stbi_load(aFaces[face].c_str(), &width, &height, nullptr, STBI_rgb_alpha), &stbi_image_free);
			if( !pixels || width <= 0 || width != height || (face > 0 && width != faceSize) )
				throw Error("Cubemap face '{}' must be a readable square image with matching dimensions", aFaces[face]);
			faceSize = width;
			glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + GLenum(face), 0, GL_SRGB8_ALPHA8,
				width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.get());
		}
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
		glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
		OGL_CHECKPOINT_ALWAYS();
		std::print("Loaded cubemap: {} (6 faces, {}x{})\n", aFaces[0], faceSize, faceSize);
	}
	catch( ... )
	{
		if( mTexture ) glDeleteTextures(1, &mTexture);
		mTexture = 0;
		throw;
	}
}

CubeMap::~CubeMap()
{
	if( mTexture ) glDeleteTextures(1, &mTexture);
}

void CubeMap::bind( unsigned aUnit ) const
{
	glActiveTexture(GL_TEXTURE0 + aUnit);
	glBindTexture(GL_TEXTURE_CUBE_MAP, mTexture);
}

Environment::Environment( RuntimeConfig const& aConfig )
	: mDay(aConfig.scene.skybox)
{
	if( aConfig.features.dayNightCycle ) mNight = std::make_unique<CubeMap>(aConfig.scene.nightbox);
	if( aConfig.features.skybox )
	{
		mSkyProgram = std::make_unique<ShaderProgram>(std::vector<ShaderProgram::ShaderSource>{
			{GL_VERTEX_SHADER, "assets/shaders/skybox.vert"}, {GL_FRAGMENT_SHADER, "assets/shaders/skybox.frag"}});
		mInverseViewProjection = glGetUniformLocation(mSkyProgram->programId(), "uInverseViewProjection");
		mNightWeight = glGetUniformLocation(mSkyProgram->programId(), "uNightWeight");
		if( mInverseViewProjection < 0 || mNightWeight < 0 ) throw Error("Skybox shader is missing required uniforms");
		glUseProgram(mSkyProgram->programId());
		glUniform1i(glGetUniformLocation(mSkyProgram->programId(), "uDaybox"), 1);
		glUniform1i(glGetUniformLocation(mSkyProgram->programId(), "uNightbox"), 2);
		glUseProgram(0);
		OGL_CHECKPOINT_ALWAYS();
		glGenVertexArrays(1, &mSkyVao);
	}
}

Environment::~Environment()
{
	if( mSkyVao ) glDeleteVertexArrays(1, &mSkyVao);
}

void Environment::bind() const
{
	mDay.bind(1);
	(mNight ? *mNight : mDay).bind(2);
	glActiveTexture(GL_TEXTURE0);
}

void Environment::draw_sky( Camera const& aCamera, float aNightWeight ) const
{
	if( !mSkyProgram ) return;

	//Remove the translation component from the view matrix so that the sky rotates only with the viewing angle, rather than shifting with the camera's position
	draw_sky(aCamera.world_to_camera(), aCamera.projection(), aNightWeight);
}

void Environment::draw_sky( Mat44f view, Mat44f const& aProjection, float aNightWeight ) const
{
    if( !mSkyProgram ) return;
	view[0,3] = view[1,3] = view[2,3] = 0.f;
	Mat44f const inverseViewProjection = invert(aProjection * view);
	GLint oldDepthFunction = 0;
	GLboolean oldDepthMask = GL_TRUE;
	glGetIntegerv(GL_DEPTH_FUNC, &oldDepthFunction);
	glGetBooleanv(GL_DEPTH_WRITEMASK, &oldDepthMask);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_FALSE);
	glUseProgram(mSkyProgram->programId());
	glUniformMatrix4fv(mInverseViewProjection, 1, GL_TRUE, inverseViewProjection.data());
	glUniform1f(mNightWeight, aNightWeight);
	bind();
	glBindVertexArray(mSkyVao);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glBindVertexArray(0);
	glUseProgram(0);
	glDepthMask(oldDepthMask);
	glDepthFunc(GLenum(oldDepthFunction));
}


DynamicCubemap::DynamicCubemap()
{
    GLint oldDraw=0, oldRead=0, oldRenderbuffer=0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&oldDraw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&oldRead);
    glGetIntegerv(GL_RENDERBUFFER_BINDING,&oldRenderbuffer);
    glGenTextures(1,&mTexture);
    glBindTexture(GL_TEXTURE_CUBE_MAP,mTexture);
    for( unsigned face=0; face<6; ++face )
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X+face,0,GL_RGBA16F,resolution,resolution,0,GL_RGBA,GL_FLOAT,nullptr);
    glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_CUBE_MAP,0);
    glGenFramebuffers(1,&mFramebuffer);
    glGenRenderbuffers(1,&mDepth);
    glBindRenderbuffer(GL_RENDERBUFFER,mDepth);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,resolution,resolution);
    glBindFramebuffer(GL_FRAMEBUFFER,mFramebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,mDepth);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_CUBE_MAP_POSITIVE_X,mTexture,0);
    GLenum const status=glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,GLuint(oldDraw));
    glBindFramebuffer(GL_READ_FRAMEBUFFER,GLuint(oldRead));
    glBindRenderbuffer(GL_RENDERBUFFER,GLuint(oldRenderbuffer));
    if( status != GL_FRAMEBUFFER_COMPLETE )
    {
        glDeleteFramebuffers(1,&mFramebuffer);
        glDeleteRenderbuffers(1,&mDepth);
        glDeleteTextures(1,&mTexture);
        throw Error("Dynamic cubemap framebuffer is incomplete: {}",status);
    }
    OGL_CHECKPOINT_ALWAYS();
}
DynamicCubemap::~DynamicCubemap()
{
    glDeleteFramebuffers(1,&mFramebuffer);
    glDeleteRenderbuffers(1,&mDepth);
    glDeleteTextures(1,&mTexture);
}
void DynamicCubemap::attach_face( unsigned face ) const
{
    glBindFramebuffer(GL_FRAMEBUFFER,mFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_CUBE_MAP_POSITIVE_X+face,mTexture,0);
}
void DynamicCubemap::bind( unsigned unit ) const
{
    glActiveTexture(GL_TEXTURE0+unit);
    glBindTexture(GL_TEXTURE_CUBE_MAP,mTexture);
}
Mat44f cubemap_view( Vec3f center, unsigned face )
{
    //The six 90-degree views follow the orientation and "up" conventions used for OpenGL cubemaps
    std::array<Vec3f,6> const directions{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
    std::array<Vec3f,6> const up{{{0,-1,0},{0,-1,0},{0,0,1},{0,0,-1},{0,-1,0},{0,-1,0}}};
    Vec3f const f=directions.at(face), right=normalize(cross(f,up.at(face))), u=cross(right,f);
    return Mat44f{{right.x,right.y,right.z,-dot(right,center),
        u.x,u.y,u.z,-dot(u,center), -f.x,-f.y,-f.z,dot(f,center), 0.f,0.f,0.f,1.f}};
}
