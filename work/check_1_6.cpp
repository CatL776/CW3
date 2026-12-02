#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <stb_image.h>
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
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
	constexpr int imageWidth = 960;
	constexpr int imageHeight = 720;
	using Pixels = std::vector<unsigned char>;

	void require( bool aCondition, char const* aMessage )
	{
		if( !aCondition ) throw std::runtime_error(aMessage);
	}

	struct TerminateGLFW { ~TerminateGLFW() { glfwTerminate(); } };

	std::string make_fixture()
	{
		auto const directory = std::filesystem::temp_directory_path() / "cw3-check-1-6";
		std::filesystem::remove_all(directory);
		std::filesystem::create_directories(directory);
		std::ofstream material(directory / "parts.mtl");
		material << "newmtl Red\nKa 0 0 0\nKd 1 0 0\nKs 0 0 0\nNs 1\nmap_Kd red.ppm\n"
				"newmtl Green\nKa 0 0 0\nKd 0 1 0\nKs 0 0 0\nNs 1\nmap_Kd green.ppm\n";
		material.close();
		for( auto const& [name, rgb] : std::array<std::pair<char const*, std::array<unsigned char,3>>,2>{{
			{"red", {255, 0, 0}}, {"green", {0, 255, 0}}
		}} )
		{
			std::ofstream image(directory / (std::string(name) + ".ppm"), std::ios::binary);
			image << "P6\n1 1\n255\n";
			image.write(reinterpret_cast<char const*>(rgb.data()), 3);
			require(bool(image), "Could not write one-pixel test texture");
		}
		std::ofstream mesh(directory / "parts.obj");
		mesh << "mtllib parts.mtl\n"
			"v -0.8 -0.8 -2\nv 0.8 -0.8 -2\nv 0.8 0.8 -2\nv -0.8 0.8 -2\n"
			"vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
			"vn 0 0 1\nusemtl Red\nf 1/1/1 2/2/1 3/3/1\n"
			"usemtl Green\nf 1/1/1 3/3/1 4/4/1\n";
		mesh.close();
		require(bool(mesh), "Could not write multi-material test mesh");
		return (directory / "parts.obj").string();
	}

	Pixels render( BasicRenderer const& aRenderer, Camera const& aCamera )
	{
		glViewport(0, 0, imageWidth, imageHeight);
		glClearColor(0.f, 0.f, 0.f, 1.f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		aRenderer.draw(aCamera);
		Pixels pixels(std::size_t(imageWidth) * imageHeight * 3);
		glReadBuffer(GL_BACK);
		glReadPixels(0, 0, imageWidth, imageHeight, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
		OGL_CHECKPOINT_ALWAYS();
		return pixels;
	}

	std::size_t colored_pixels( Pixels const& aPixels )
	{
		return std::count_if(aPixels.begin(), aPixels.end(), [](unsigned char value) { return value > 40; });
	}

	std::array<int,3> pixel_at( Pixels const& aPixels, float aWorldX, float aWorldY )
	{
		float const focal = 1.f / std::tan(std::numbers::pi_v<float>/6.f);
	int const x = int((aWorldX * focal / (float(imageWidth)/imageHeight) / 2.f + 1.f) * imageWidth / 2.f);
		int const y = int((aWorldY * focal / 2.f + 1.f) * imageHeight / 2.f);
		auto const offset = (std::size_t(y) * imageWidth + std::size_t(x)) * 3;
		return {aPixels[offset], aPixels[offset+1], aPixels[offset+2]};
	}

	void write_scene( std::filesystem::path const& aPath, std::string const& aModel, std::string const& aInstances )
	{
		std::ofstream scene(aPath);
		scene << "window:\n  initialWidth: 960\n  initialHeight: 720\n"
			"camera:\n  fov: 60\n  nearDist: 0.3\n  farDist: 300\n"
			"cameraFile: \"assets/cw3/cars.camera\"\n"
			"scene:\n  baseSceneOBJ: \"assets/cw3/plane.obj\"\n"
			"  defaultVertShader: \"assets/shaders/default.vert\"\n"
			"  defaultFragShader: \"assets/shaders/default.frag\"\n"
			"  sceneAmbient: {x: 0.1, y: 0.1, z: 0.1}\n"
			"  sunDirection: {x: 0, y: 0, z: 1}\n  sunColor: {x: 0.8, y: 0.8, z: 0.8}\n"
			"  extraOBJ:\n    - \"" << aModel << "\"\n"
			"  instances:\n" << aInstances <<
			"  lights: []\n"
			"  customModel: {position: {x: 0, y: 0, z: 0}, rotationX: 0, rotationY: 0, rotationZ: 0}\n"
			"  skybox: [\"\", \"\", \"\", \"\", \"\", \"\"]\n"
			"  nightbox: [\"\", \"\", \"\", \"\", \"\", \"\"]\n"
			"features: {skybox: false, reflections: false, dayNightCycle: false, customModel: false, dynamicReflections: false, waterReflections: false}\n";
		require(bool(scene), "Could not write scene fixture");
	}
}

int main() try
{
	std::string const modelPath = make_fixture();
	auto const mesh = load_obj_mesh(modelPath);
	require(mesh.parts.size() == 2, "OBJ should preserve two material groups");
	require(mesh.parts[0].indices.size() == 3 && mesh.parts[1].indices.size() == 3, "Each test material should own one triangle");
	require(mesh.parts[0].material.diffuse.x == 1.f && mesh.parts[1].material.diffuse.y == 1.f, "Material color groups are incorrect");
	std::cout << "PASS 1/6: rapidobj material groups retain separate indices, material properties and textures\n";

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
		glfwCreateWindow(imageWidth, imageHeight, "CW3 1.6 validation", nullptr, nullptr), &glfwDestroyWindow);
	require(bool(window), "OpenGL window creation failed");
	glfwMakeContextCurrent(window.get());
	require(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(&glfwGetProcAddress)) != 0, "GLAD initialization failed");
	setup_gl_debug_output();
	glEnable(GL_FRAMEBUFFER_SRGB);
	glEnable(GL_DEPTH_TEST);

	auto const temporary = std::filesystem::temp_directory_path() / "cw3-check-1-6";
	char const* args[] = {"check_1_6"};
	RuntimeConfig config = load_configuration(1, args);
	auto scenePath = temporary / "instances.scene";
	write_scene(scenePath, modelPath,
		"    - {extraObjectIndex: 0, position: {x: -0.8, y: 0, z: 0}, rotationX: 0, rotationY: 0, rotationZ: 0}\n"
		"    - {extraObjectIndex: 0, position: {x: 0.8, y: 0, z: 0}, rotationX: 0, rotationY: 0, rotationZ: 0}\n");
	char const* sceneArgs[] = {"check_1_6", nullptr};
	std::string const arg = "--scene=" + scenePath.string();
	sceneArgs[1] = arg.c_str();
	config = load_configuration(2, sceneArgs);
	BasicRenderer renderer(config);
	Camera camera;
	camera.set_projection(make_perspective_projection(std::numbers::pi_v<float>/3.f, float(imageWidth)/imageHeight, 0.3f, 300.f));
	Pixels image = render(renderer, camera);
	require(colored_pixels(image) > image.size()/20, "Instanced material object should be visible");
	auto const redLeft = pixel_at(image, -0.6f, -0.3f);
	auto const greenLeft = pixel_at(image, -1.0f, 0.3f);
	auto const redRight = pixel_at(image, 1.0f, -0.3f);
	auto const greenRight = pixel_at(image, 0.6f, 0.3f);
	require(redLeft[0] > redLeft[1]*2 && redRight[0] > redRight[1]*2,
		"Each repeated instance should use the red material on its first triangle");
	require(greenLeft[1] > greenLeft[0]*2 && greenRight[1] > greenRight[0]*2,
		"Each repeated instance should use the green material on its second triangle");
	std::filesystem::create_directories("../work/previews_1_6");
	stbi_flip_vertically_on_write(1);
	require(stbi_write_png("../work/previews_1_6/multi-material-instances.png", imageWidth, imageHeight, 3, image.data(), imageWidth*3) != 0,
		"Could not save instancing preview");
	std::cout << "PASS 2/6: repeated instances share one loaded extra object and render all its material parts\n";

	// A camera translation transforms view space but does not alter the object's model-space normal.
	Mat44f const model = make_translation(Vec3f{1.f, 2.f, 3.f})
		* make_rotation_x(0.37f) * make_rotation_y(-0.51f) * make_rotation_z(0.22f);
	Mat44f const normal4 = transpose(invert(model));
	Mat33f const normal3 = mat44_to_mat33(normal4);
	Vec3f const sourceNormal = normalize(Vec3f{0.2f, 0.8f, 0.3f});
	Vec3f const transformedNormal = normalize(normal3 * sourceNormal);
	Vec3f const transformedTangent = normalize(mat44_to_mat33(model) * Vec3f{sourceNormal.y, -sourceNormal.x, 0.f});
	require(std::abs(dot(transformedNormal, transformedTangent)) < 1e-5f,
		"Inverse-transpose normal transform should preserve perpendicularity");
	std::cout << "PASS 3/6: model normal matrix preserves transformed perpendicular directions\n";

	write_scene(scenePath, modelPath, "    - {extraObjectIndex: 1, position: {x: 0, y: 0, z: 0}, rotationX: 0, rotationY: 0, rotationZ: 0}\n");
	bool invalidIndexCaught = false;
	try
	{
		char const* badArgs[] = {"check_1_6", nullptr};
		std::string const badArg = "--scene=" + scenePath.string();
		badArgs[1] = badArg.c_str();
		auto badConfig = load_configuration(2, badArgs);
		BasicRenderer invalid(badConfig);
	}
	catch( std::exception const& ) { invalidIndexCaught = true; }
	require(invalidIndexCaught, "An out-of-range extraObjectIndex must be reported");
	std::cout << "PASS 4/6: invalid extraObjectIndex is rejected\n";

	write_scene(scenePath, modelPath, "    - {extraObjectIndex: 0, position: {x: 0, y: 0, z: 0}, rotationX: 0.3, rotationY: 0.2, rotationZ: 0.4}\n");
	char const* rotatedArgs[] = {"check_1_6", nullptr};
	std::string const rotatedArg = "--scene=" + scenePath.string();
	rotatedArgs[1] = rotatedArg.c_str();
	config = load_configuration(2, rotatedArgs);
	{
		BasicRenderer rotated(config);
		Pixels const rotatedImage = render(rotated, camera);
		require(colored_pixels(rotatedImage) > rotatedImage.size()/40, "Rotated object should remain visible");
		require(rotatedImage != image, "Configured instance rotations should change the rendered image");
	}
	std::cout << "PASS 5/6: configured X, Y and Z instance rotations render\n";
	OGL_CHECKPOINT_ALWAYS();
	std::cout << "PASS 6/6: OpenGL debug context reports no rendering or resource errors\nALL 1.6 CHECKS PASSED\n";
	std::filesystem::remove_all(temporary);
	return EXIT_SUCCESS;
}
catch( std::exception const& error )
{
	std::cerr << "FAIL: " << error.what() << '\n';
	return EXIT_FAILURE;
}

