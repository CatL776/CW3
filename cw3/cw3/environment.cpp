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

void DayNightClock::advance( float aSeconds, bool aPaused )
{
	if( !std::isfinite(aSeconds) || aSeconds < 0.f )
		throw Error("Day/night delta time must be finite and non-negative");
	// 2.3：真实 30 秒对应游戏 24 小时；暂停时不累计时间。
	if( !aPaused ) mHour = std::fmod(mHour + double(aSeconds) * (24.0/30.0), 24.0);
}

float DayNightClock::night_weight( double aHour ) noexcept
{
	double const h = std::fmod(std::fmod(aHour, 24.0) + 24.0, 24.0);
	// 2.3：10–16 时纯白天，22–04 时纯夜晚，中间六小时线性混合。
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
		// 2.1：六张图片按 +X、-X、+Y、-Y、+Z、-Z 上传，不沿用二维纹理的翻转状态。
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
	// 2.1：移除视图矩阵的平移，天空只随视角转动，不随相机位置移动。
	Mat44f view = aCamera.world_to_camera();
	view[0,3] = view[1,3] = view[2,3] = 0.f;
	Mat44f const inverseViewProjection = invert(aCamera.projection() * view);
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
