#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <numbers>
#include <stdexcept>

#include <support/checkpoint.hpp>
#include <support/debug_output.hpp>
#include <vmlib/transform3d.hpp>

#include "camera.hpp"
#include "mesh.hpp"
#include "renderer.hpp"
#include "runconfig.hpp"

namespace
{
	constexpr int imageSize = 128;
	using Color = std::array<float, 3>;

	void require( bool aCondition, char const* aMessage )
	{
		if( !aCondition ) throw std::runtime_error(aMessage);
	}

	struct TerminateGLFW { ~TerminateGLFW() { glfwTerminate(); } };

	struct Fixture
	{
		std::filesystem::path directory = std::filesystem::temp_directory_path() / "cw3-check-1-5-material";
		std::string objPath;
		Color textureLinear;

		Fixture()
		{
			std::filesystem::remove_all(directory);
			std::filesystem::create_directories(directory);
			unsigned char const texel[]{128, 96, 64};
			std::ofstream image(directory / "solid.ppm", std::ios::binary);
			image << "P6\n1 1\n255\n";
			image.write(reinterpret_cast<char const*>(texel), sizeof(texel));
			require(bool(image), "Failed to write the test texture");
			textureLinear = {srgb_to_linear(texel[0]), srgb_to_linear(texel[1]), srgb_to_linear(texel[2])};

			std::ofstream material(directory / "test.mtl");
			material << "newmtl Test\nKa 0.5 0.25 0.75\nKd 0.3 0.4 0.5\nKs 0.1 0.2 0.15\nNs 8\nmap_Kd solid.ppm\n";
			require(bool(material), "Failed to write the test material");

			std::ofstream mesh(directory / "test.obj");
			mesh << "mtllib test.mtl\n"
				"v -1 -1 -2\nv 1 -1 -2\nv 1 1 -2\nv -1 1 -2\n"
				"vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
				"vn 0 0 1\nusemtl Test\nf 1/1/1 2/2/1 3/3/1\nf 1/1/1 3/3/1 4/4/1\n";
			require(bool(mesh), "Failed to write the test mesh");
			objPath = (directory / "test.obj").string();
		}

		~Fixture() { std::filesystem::remove_all(directory); }

		static float srgb_to_linear( unsigned char aValue )
		{
			float const value = aValue / 255.f;
			return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
		}
	};

	float linear_to_srgb( float aValue )
	{
		aValue = std::clamp(aValue, 0.f, 1.f);
		float const srgb = aValue <= 0.0031308f ? 12.92f * aValue : 1.055f * std::pow(aValue, 1.f/2.4f) - 0.055f;
		return std::round(srgb * 255.f);
	}

	Color expected( RuntimeConfig const& aConfig, MeshMaterial const& aMaterial, Color aTexture, float aNdotL, float aNdotH )
	{
		Color result{};
		for( std::size_t channel = 0; channel < 3; ++channel )
		{
			float const ka = aMaterial.ambient[channel] * aConfig.scene.sceneAmbient[channel] * aTexture[channel];
			float const kd = aMaterial.diffuse[channel] * aTexture[channel] * aNdotL;
			float const ks = aMaterial.specular[channel] * std::pow(aNdotH, aMaterial.shininess);
			result[channel] = linear_to_srgb(ka + aConfig.scene.sunColor[channel] * (kd + ks));
		}
		return result;
	}

	Color read_center( BasicRenderer const& aRenderer, Camera const& aCamera )
	{
		glViewport(0, 0, imageSize, imageSize);
		glClearColor(0.f, 0.f, 0.f, 1.f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		aRenderer.draw(aCamera);
		std::array<unsigned char, 3> pixel{};
		glReadBuffer(GL_BACK);
		glReadPixels(imageSize/2, imageSize/2, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, pixel.data());
		OGL_CHECKPOINT_ALWAYS();
		return {float(pixel[0]), float(pixel[1]), float(pixel[2])};
	}

	void expect_color( Color aActual, Color aExpected, char const* aLabel )
	{
		for( std::size_t channel = 0; channel < 3; ++channel )
			if( std::abs(aActual[channel] - aExpected[channel]) > 3.f )
				throw std::runtime_error(std::string(aLabel) + " channel " + std::to_string(channel)
					+ ": expected " + std::to_string(aExpected[channel]) + ", got " + std::to_string(aActual[channel]));
	}
}

int main() try
{
	Fixture fixture;
	auto const mesh = load_obj_mesh(fixture.objPath);
	require(mesh.material.diffuse.x == 0.3f && mesh.material.specular.y == 0.2f && mesh.material.shininess == 8.f,
		"MTL material properties were not loaded");
	require(mesh.diffuseTexturePath == (fixture.directory / "solid.ppm").string(), "MTL diffuse map path was not resolved");
	std::cout << "PASS 1/5: MTL Ka, Kd, Ks, Ns and map_Kd are loaded\n";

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
		glfwCreateWindow(imageSize, imageSize, "CW3 1.5 validation", nullptr, nullptr), &glfwDestroyWindow);
	require(bool(window), "OpenGL window creation failed");
	glfwMakeContextCurrent(window.get());
	require(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(&glfwGetProcAddress)) != 0, "GLAD initialization failed");
	setup_gl_debug_output();
	glEnable(GL_FRAMEBUFFER_SRGB);
	glEnable(GL_DEPTH_TEST);

	char const* args[] = {"check_1_5"};
	RuntimeConfig config = load_configuration(1, args);
	config.features = {false,false,false,false,false,false};
	config.scene.baseSceneOBJ = fixture.objPath;
	config.scene.sceneAmbient = Vec3f{0.1f, 0.15f, 0.2f};
	config.scene.sunDirection = Vec3f{0.f, 0.f, 1.f};
	config.scene.sunColor = Vec3f{0.4f, 0.3f, 0.2f};
	Camera camera;
	camera.set_projection(make_perspective_projection(std::numbers::pi_v<float>/3.f, 1.f, 0.3f, 300.f));
	Color actual{};
	{
		// 1.5：使用正式着色器和渲染器，在已知材质、法线和灯光下测中心像素。
		BasicRenderer renderer(config);
		actual = read_center(renderer, camera);
	}
	expect_color(actual, expected(config, mesh.material, fixture.textureLinear, 1.f, 1.f), "ambient + diffuse + specular");
	std::cout << "PASS 2/5: ambient, textured diffuse and shared-color Blinn-Phong specular match formula\n";

	config.scene.sunColor = Vec3f{0.f, 0.f, 0.f};
	{
		BasicRenderer renderer(config);
		actual = read_center(renderer, camera);
	}
	expect_color(actual, expected(config, mesh.material, fixture.textureLinear, 1.f, 1.f), "zero sun color");
	std::cout << "PASS 3/5: zero sunColor disables both direct diffuse and specular light\n";

	config.scene.sunColor = Vec3f{0.4f, 0.3f, 0.2f};
	config.scene.sceneAmbient = Vec3f{0.f, 0.f, 0.f};
	config.scene.sunDirection = normalize(Vec3f{0.f, 0.6f, 0.8f});
	{
		BasicRenderer renderer(config);
		actual = read_center(renderer, camera);
	}
	float const nDotH = std::sqrt((1.f + 0.8f) / 2.f);
	expect_color(actual, expected(config, mesh.material, fixture.textureLinear, 0.8f, nDotH), "oblique diffuse and specular");
	std::cout << "PASS 4/5: oblique light uses N dot L diffuse and normalized half-vector specular\n";

	config.scene.sunDirection = Vec3f{0.f, 0.6f, 0.8f};
	{
		BasicRenderer renderer(config);
		actual = read_center(renderer, camera);
	}
	expect_color(actual, expected(config, mesh.material, fixture.textureLinear, 0.8f, nDotH), "normalized sun direction");
	std::cout << "PASS 5/5: directional light is normalized before use\n";
	OGL_CHECKPOINT_ALWAYS();
	std::cout << "ALL 1.5 CHECKS PASSED\n";
	return EXIT_SUCCESS;
}
catch( std::exception const& error )
{
	std::cerr << "FAIL: " << error.what() << '\n';
	return EXIT_FAILURE;
}

