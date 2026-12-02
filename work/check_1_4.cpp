#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <stb_image.h>
#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <vector>

#include <support/checkpoint.hpp>
#include <support/debug_output.hpp>
#include <vmlib/transform3d.hpp>

#include "camera.hpp"
#include "mesh.hpp"
#include "renderer.hpp"
#include "runconfig.hpp"

namespace
{
	constexpr int width = 1280;
	constexpr int height = 720;
	using Pixels = std::vector<unsigned char>;

	void require( bool aCondition, char const* aMessage )
	{
		if( !aCondition ) throw std::runtime_error(aMessage);
	}

	struct TerminateGLFW { ~TerminateGLFW() { glfwTerminate(); } };

	Pixels render( BasicRenderer const& aRenderer, Camera const& aCamera )
	{
		glViewport(0, 0, width, height);
		glClearColor(0.f, 0.f, 0.f, 1.f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		aRenderer.draw(aCamera);
		Pixels pixels(std::size_t(width) * height * 3);
		glReadBuffer(GL_BACK);
		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
		OGL_CHECKPOINT_ALWAYS();
		return pixels;
	}

	unsigned char channel( Pixels const& aPixels, int aX, int aY, int aChannel )
	{
		return aPixels[(std::size_t(aY) * width + std::size_t(aX)) * 3 + std::size_t(aChannel)];
	}
}

int main() try
{
	MeshData const mesh = load_obj_mesh("assets/cw3/quad.obj");
	require(mesh.diffuseTexturePath == "assets/cw3/quad.png", "map_Kd must resolve relative to the OBJ directory");
	require(mesh.vertices.size() == 4 && mesh.indices.size() == 6, "Quad mesh should retain four UV vertices and two triangles");
	std::cout << "PASS 1/5: OBJ map_Kd path and UV data loaded\n";

	require(glfwInit() == GLFW_TRUE, "GLFW initialization failed");
	TerminateGLFW cleanup;
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_SRGB_CAPABLE, GLFW_TRUE);
	glfwWindowHint(GLFW_DEPTH_BITS, 24);
	glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
	std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window(
		glfwCreateWindow(width, height, "CW3 1.4 validation", nullptr, nullptr), &glfwDestroyWindow);
	require(bool(window), "OpenGL window creation failed");
	glfwMakeContextCurrent(window.get());
	require(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(&glfwGetProcAddress)) != 0, "GLAD initialization failed");
	setup_gl_debug_output();
	glEnable(GL_FRAMEBUFFER_SRGB);
	glEnable(GL_DEPTH_TEST);

	char const* args[] = {"check_1_4", "--scene=assets/cw3/texquad.scene"};
	RuntimeConfig config = load_configuration(2, args);
	config.features = {false,false,false,false,false,false};
	Camera camera;
	camera.set_projection(make_perspective_projection(config.camera.fov * std::numbers::pi_v<float>/180.f,
		float(width)/height, config.camera.nearDist, config.camera.farDist));
	if( config.cameraFile ) camera.load_from_file(config.cameraFile->c_str());
	Pixels pixels;
	{
		// 1.4：复用正式程序的网格、材质纹理、着色器与相机渲染路径。
		BasicRenderer renderer(config);
		pixels = render(renderer, camera);
	}
	std::size_t blue = 0, white = 0, clear = 0;
	for( std::size_t i = 0; i < pixels.size(); i += 3 )
	{
		auto const r = pixels[i], g = pixels[i+1], b = pixels[i+2];
		if( r == 0 && g == 0 && b == 0 ) ++clear;
		if( b > r + 35 && g > r + 35 ) ++blue;
		if( r > 220 && g > 220 && b > 220 ) ++white;
	}
	require(blue > 100000, "Textured quad should display the blue coursework poster");
	require(white > 10000, "Textured quad should display the white title glyphs");
	require(clear > 100000, "Textured quad should preserve the clear background outside the mesh");
	auto const middle = std::size_t(height/2) * width + width/2;
	require(pixels[middle*3+2] > pixels[middle*3] + 35, "The center should show the diffuse texture, not white fallback or lighting");
	std::cout << "PASS 2/5: diffuse map is visible without lighting; background remains uncovered\n";

	int imageWidth = 0, imageHeight = 0;
	std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> source(
		stbi_load("assets/cw3/quad.png", &imageWidth, &imageHeight, nullptr, STBI_rgb), &stbi_image_free);
	require(bool(source) && imageWidth == imageHeight, "Unable to inspect square reference texture");
	// Compare source landmarks against perspective-projected UV samples. The vertical inversion in the
	// expression represents the OBJ bottom-left UV origin relative to the PNG top-left row order.
	float const f = 1.f / std::tan(config.camera.fov * std::numbers::pi_v<float> / 360.f);
	int checked = 0;
	for( float v : {0.12f, 0.27f, 0.39f, 0.52f, 0.65f, 0.78f, 0.9f} )
		for( float u : {0.12f, 0.25f, 0.5f, 0.75f, 0.88f} )
		{
			float const ndcX = (2.f*u - 1.f) * f / (float(width)/height) / 2.f;
			float const ndcY = (2.f*v - 1.f) * f / 2.f;
			int const px = int((ndcX + 1.f) * width / 2.f);
			int const py = int((ndcY + 1.f) * height / 2.f);
			if( px < 0 || px >= width || py < 0 || py >= height ) continue;
		float const sourceU = u;
		float const sourceV = 1.f - v;
			int const sx = std::clamp(int(sourceU * imageWidth), 0, imageWidth-1);
			int const sy = std::clamp(int(sourceV * imageHeight), 0, imageHeight-1);
			int const r = source.get()[(std::size_t(sy)*imageWidth + sx)*3];
			int const g = source.get()[(std::size_t(sy)*imageWidth + sx)*3+1];
			int const b = source.get()[(std::size_t(sy)*imageWidth + sx)*3+2];
			int const dr = int(channel(pixels, px, py, 0))-r;
			int const dg = int(channel(pixels, px, py, 1))-g;
			int const db = int(channel(pixels, px, py, 2))-b;
			if( std::abs(dr) + std::abs(dg) + std::abs(db) < 105 ) ++checked;
		}
	require(checked >= 24, "Rendered texture landmarks do not match the upright OBJ UV orientation");
	std::cout << "PASS 3/5: rendered texture landmarks match upright UV orientation (" << checked << " samples)\n";

	char const* terrainArgs[] = {"check_1_4"};
	RuntimeConfig terrainConfig = load_configuration(1, terrainArgs);
	terrainConfig.features = {false,false,false,false,false,false};
	Camera terrainCamera;
	terrainCamera.set_projection(make_perspective_projection(terrainConfig.camera.fov * std::numbers::pi_v<float>/180.f,
		float(width)/height, terrainConfig.camera.nearDist, terrainConfig.camera.farDist));
	terrainCamera.load_from_file("assets/cw3/hut1280x720.camera");
	Pixels terrainPixels;
	{
		// 1.4：再用默认场景检查课程地形实际 map_Kd，而不只检查测试四边形。
		BasicRenderer renderer(terrainConfig);
		terrainPixels = render(renderer, terrainCamera);
	}
	std::size_t colored = 0;
	for( std::size_t i = 0; i < terrainPixels.size(); i += 3 )
		if( terrainPixels[i] + terrainPixels[i+1] + terrainPixels[i+2] > 60 ) ++colored;
	require(colored > 100000, "Default terrain orthophoto should cover a substantial part of the image");
	std::cout << "PASS 4/5: default terrain orthophoto renders from its OBJ material\n";

	std::filesystem::create_directories("../work/previews_1_4");
	stbi_flip_vertically_on_write(1);
	require(stbi_write_png("../work/previews_1_4/texquad.png", width, height, 3, pixels.data(), width*3) != 0,
		"Unable to save texture test preview");
	require(stbi_write_png("../work/previews_1_4/terrain-textured.png", width, height, 3, terrainPixels.data(), width*3) != 0,
		"Unable to save terrain texture preview");
	OGL_CHECKPOINT_ALWAYS();
	std::cout << "PASS 5/5: textured shader and OpenGL resource cleanup produced no errors\nALL 1.4 CHECKS PASSED\n";
	return 0;
}
catch( std::exception const& error )
{
	std::cerr << "FAIL: " << error.what() << '\n';
	return 1;
}

