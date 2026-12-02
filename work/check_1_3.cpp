#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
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
	struct TerminateGLFW { ~TerminateGLFW() { glfwTerminate(); } };
	using Pixels = std::vector<unsigned char>;
	constexpr int width = 1280, height = 720;

	void require( bool aCondition, char const* aMessage )
	{
		if( !aCondition ) throw std::runtime_error(aMessage);
	}

	Camera default_camera( float aAspect = float(width)/height )
	{
		Camera camera;
		camera.set_projection(make_perspective_projection(std::numbers::pi_v<float>/3.f, aAspect, 0.3f, 300.f));
		return camera;
	}

	Pixels frame( BasicRenderer const& aRenderer, Camera const& aCamera, int aWidth = width, int aHeight = height )
	{
		glViewport(0, 0, aWidth, aHeight);
		glClearColor(0.f, 0.f, 0.f, 1.f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		aRenderer.draw(aCamera);
		Pixels pixels(std::size_t(aWidth) * std::size_t(aHeight) * 3);
		glReadBuffer(GL_BACK);
		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(0, 0, aWidth, aHeight, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
		OGL_CHECKPOINT_ALWAYS();
		return pixels;
	}

	void save( Pixels const& aPixels, char const* aName, int aWidth = width, int aHeight = height )
	{
		stbi_flip_vertically_on_write(1);
		auto const path = std::filesystem::path("../work/previews_1_3") / aName;
		require(stbi_write_png(path.c_str(), aWidth, aHeight, 3, aPixels.data(), aWidth*3) != 0, "Unable to save preview");
	}



	void expect_visible( Pixels const& aPixels )
	{
		auto const lit = std::count_if(aPixels.begin(), aPixels.end(), [](unsigned char value) { return value > 30; });
		require(lit > static_cast<std::ptrdiff_t>(aPixels.size()/100), "Rendered scene has too few visible pixels");
	}

	std::string fixture( std::filesystem::path const& aDirectory, char const* aName, std::string const& aContents )
	{
		auto const path = aDirectory / aName;
		std::ofstream file(path);
		file << aContents;
		file.close();
		require(bool(file), "Unable to write test fixture");
		return path.string();
	}

	void expect_load_failure( std::string const& aPath )
	{
		bool caught = false;
		try { auto const mesh = load_obj_mesh(aPath); }
		catch( std::exception const& ) { caught = true; }
		require(caught, "Invalid OBJ must report an error");
	}
}

int main() try
{
	require(glfwInit() == GLFW_TRUE, "GLFW initialization failed");
	TerminateGLFW cleanup;
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_SRGB_CAPABLE, GLFW_TRUE);
	glfwWindowHint(GLFW_DEPTH_BITS, 24);
	glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
	std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window(glfwCreateWindow(width, height, "CW3 1.3 validation", nullptr, nullptr), &glfwDestroyWindow);
	require(bool(window), "OpenGL window creation failed");
	glfwMakeContextCurrent(window.get());
	require(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(&glfwGetProcAddress)) != 0, "GLAD initialization failed");
	setup_gl_debug_output();
	glEnable(GL_FRAMEBUFFER_SRGB);
	glEnable(GL_DEPTH_TEST);
	std::filesystem::create_directories("../work/previews_1_3");
	auto const temporary = std::filesystem::temp_directory_path() / "cw3-check-1-3-data";
	std::filesystem::create_directories(temporary);

	char const* args[] = {"check_1_3"};
	RuntimeConfig config = load_configuration(1, args);
	config.features = {false,false,false,false,false,false};
	// 1.3：直接使用实际渲染器，读取帧缓冲像素验证方向光和深度遮挡。
	RuntimeConfig testConfig = config;
	testConfig.scene.baseSceneOBJ = "assets/cw3/quad.obj";
	Camera camera = default_camera();
	Pixels quad;
	{
		BasicRenderer renderer(testConfig);
		quad = frame(renderer, camera);
		expect_visible(quad);
		require(quad.front() == 0, "Background should remain clear");
		expect_visible(quad);
		save(quad, "quad.png");
		Camera moved = camera;
		moved.move(Vec3f{0.5f, 0.f, 0.f});
		require(frame(renderer, moved) != quad, "Changing the camera must change the image");
		Camera rotated = camera;
		rotated.orient(10.f, 0.f);
		require(frame(renderer, rotated) != quad, "Camera orientation must affect projection");
	}
	std::cout << "PASS 1/8: quad visibility, background and camera movement\n";

	std::string const vertices = "v -1 -1 -2\nv 1 -1 -2\nv 1 1 -2\nv -1 1 -2\n";
	testConfig.scene.baseSceneOBJ = fixture(temporary, "quad-normal.obj", vertices + "vn 0 1 0\nf 1//1 2//1 3//1 4//1\n");
	{
		auto const mesh = load_obj_mesh(testConfig.scene.baseSceneOBJ);
		require(mesh.vertices.size() == 4 && mesh.indices.size() == 6, "Quad triangulation and vertex reuse failed");
		BasicRenderer renderer(testConfig);
		expect_visible(frame(renderer, camera));
	}
	std::cout << "PASS 2/8: polygon triangulation, vertex reuse and visibility\n";

	testConfig.scene.baseSceneOBJ = fixture(temporary, "hard-edge.obj", vertices + "vn 0 0 1\nvn 0 1 0\nf 1//1 2//1 3//1\nf 1//2 3//2 4//2\n");
	require(load_obj_mesh(testConfig.scene.baseSceneOBJ).vertices.size() == 6, "Distinct normals must preserve hard edges");
	std::cout << "PASS 3/8: shared positions with different normals remain separate\n";

	testConfig.scene.baseSceneOBJ = fixture(temporary, "depth.obj", vertices + "v -2 -2 -4\nv 2 -2 -4\nv 2 2 -4\nv -2 2 -4\nvn 0 0 1\nvn 0 1 0\nf 1//1 2//1 3//1\nf 1//1 3//1 4//1\nf 5//2 6//2 7//2\nf 5//2 7//2 8//2\n");
	{
		BasicRenderer renderer(testConfig);
		Pixels const withDepth = frame(renderer, camera);
		glDisable(GL_DEPTH_TEST);
		Pixels const withoutDepth = frame(renderer, camera);
		glEnable(GL_DEPTH_TEST);
		expect_visible(withoutDepth);
		require(withDepth != withoutDepth, "Depth testing should select the nearer surface");
	}
	std::cout << "PASS 4/8: depth test hides farther triangles even when drawn later\n";

	auto const zero = fixture(temporary, "zero-normal.obj", vertices + "vn 0 0 0\nf 1//1 2//1 3//1\n");
	for( auto const& vertex : load_obj_mesh(zero).vertices )
		require(std::abs(length(vertex.normal)-1.f) < 1e-5f && vertex.normal.z > 0.99f, "Zero normal must use geometric normal");
	auto const degenerate = fixture(temporary, "degenerate.obj", "v 0 0 0\nv 1 0 0\nv 2 0 0\nvn 0 0 0\nf 1//1 2//1 3//1\n");
	for( auto const& vertex : load_obj_mesh(degenerate).vertices )
		require(std::abs(length(vertex.normal)-1.f) < 1e-5f, "Degenerate face must not create invalid normals");
	expect_load_failure((temporary / "missing.obj").string());
	expect_load_failure(fixture(temporary, "no-normal.obj", vertices + "f 1 2 3\n"));
	expect_load_failure(fixture(temporary, "empty.obj", "# empty\n"));
	std::cout << "PASS 5/8: zero normals, degenerate triangles and invalid input\n";

	{
		BasicRenderer terrain(config);
		auto const initial = frame(terrain, camera);
		expect_visible(initial);
		save(initial, "terrain-default.png");
		Camera hut = default_camera();
		hut.load_from_file("assets/cw3/hut1280x720.camera");
		auto const hutImage = frame(terrain, hut);
		expect_visible(hutImage);
		require(hutImage != initial, "Loaded camera must change the terrain view");
		save(hutImage, "terrain-hut-camera.png");
		Camera portrait = default_camera(720.f/720.f);
		auto const square = frame(terrain, portrait, 720, 720);
		expect_visible(square);
		save(square, "terrain-square.png", 720, 720);
	}
	std::cout << "PASS 6/8: real terrain, saved camera, projection aspect and PNG previews\n";

	char const* shadingArgs[] = {"check_1_3", "--scene=assets/cw3/shading1a.scene"};
	auto const shading = load_configuration(2, shadingArgs);
	{
		BasicRenderer renderer(shading);
		Camera view = default_camera();
		view.load_from_file(shading.cameraFile->c_str());
		auto const image = frame(renderer, view);
		expect_visible(image);
		save(image, "shading-geometry.png");
	}
	std::cout << "PASS 7/8: alternate configured OBJ and saved camera\n";
	OGL_CHECKPOINT_ALWAYS();
	std::filesystem::remove_all(temporary);
	std::cout << "PASS 8/8: shader compilation, drawing and resource destruction without OpenGL errors\nALL 1.3 CHECKS PASSED\n";
	return 0;
}
catch( std::exception const& error )
{
	std::cerr << "FAIL: " << error.what() << '\n';
	return 1;
}
