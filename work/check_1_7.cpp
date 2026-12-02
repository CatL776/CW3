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
	using Color = std::array<float,3>;

	void require( bool aCondition, char const* aMessage )
	{
		if( !aCondition ) throw std::runtime_error(aMessage);
	}

	struct TerminateGLFW { ~TerminateGLFW() { glfwTerminate(); } };

	struct Fixture
	{
		std::filesystem::path directory = std::filesystem::temp_directory_path() / "cw3-check-1-7";
		std::string objPath;
		Color textureLinear{};

		Fixture()
		{
			std::filesystem::remove_all(directory);
			std::filesystem::create_directories(directory);
			unsigned char const texel[]{128, 96, 64};
			std::ofstream image(directory / "solid.ppm", std::ios::binary);
			image << "P6\n1 1\n255\n";
			image.write(reinterpret_cast<char const*>(texel), 3);
			require(bool(image), "Could not write local-light texture");
			for( std::size_t channel = 0; channel < 3; ++channel )
			{
				float const value = texel[channel] / 255.f;
				textureLinear[channel] = value <= 0.04045f ? value/12.92f : std::pow((value+0.055f)/1.055f, 2.4f);
			}
			std::ofstream material(directory / "light.mtl");
			material << "newmtl Test\nKa 0.5 0.25 0.75\nKd 0.3 0.4 0.5\nKs 0.1 0.2 0.15\nNs 8\nmap_Kd solid.ppm\n";
			require(bool(material), "Could not write local-light material");
			std::ofstream mesh(directory / "light.obj");
			mesh << "mtllib light.mtl\nv -1 -1 -2\nv 1 -1 -2\nv 1 1 -2\nv -1 1 -2\n"
				"vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nvn 0 0 1\nusemtl Test\n"
				"f 1/1/1 2/2/1 3/3/1\nf 1/1/1 3/3/1 4/4/1\n";
			require(bool(mesh), "Could not write local-light mesh");
			objPath = (directory / "light.obj").string();
		}
		~Fixture() { std::filesystem::remove_all(directory); }
	};

	float srgb( float aLinear )
	{
		aLinear = std::clamp(aLinear, 0.f, 1.f);
		float const value = aLinear <= 0.0031308f ? 12.92f*aLinear : 1.055f*std::pow(aLinear, 1.f/2.4f)-0.055f;
		return std::round(value*255.f);
	}

	Color expected( MeshMaterial const& aMaterial, Color aTexel, Vec3f aLightColor, float aDistanceSquared, int aLightCount = 1 )
	{
		Color result{};
		for( std::size_t c = 0; c < 3; ++c )
		{
			float const diffuse = aMaterial.diffuse[c] * aTexel[c];
			float const specular = aMaterial.specular[c];
			float const value = float(aLightCount) * aLightColor[c] * (diffuse + specular) / aDistanceSquared;
			result[c] = srgb(value);
		}
		return result;
	}

	Color render_center( BasicRenderer const& aRenderer, Camera const& aCamera )
	{
		glViewport(0, 0, imageSize, imageSize);
		glClearColor(0.f, 0.f, 0.f, 1.f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		aRenderer.draw(aCamera);
		std::array<unsigned char,3> pixel{};
		glReadBuffer(GL_BACK);
		glReadPixels(imageSize/2, imageSize/2, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, pixel.data());
		OGL_CHECKPOINT_ALWAYS();
		return {float(pixel[0]), float(pixel[1]), float(pixel[2])};
	}

	void expect_color( Color aActual, Color aExpected, char const* aLabel )
	{
		for( std::size_t c = 0; c < 3; ++c )
			if( std::abs(aActual[c] - aExpected[c]) > 3.f )
				throw std::runtime_error(std::string(aLabel) + " channel " + std::to_string(c)
					+ ": expected " + std::to_string(aExpected[c]) + ", got " + std::to_string(aActual[c]));
	}
}

int main() try
{
	Fixture fixture;
	MeshData const mesh = load_obj_mesh(fixture.objPath);
	require(mesh.parts.size() == 1, "Point-light mesh should have one material part");
	std::cout << "PASS 1/6: local-light test material and texture loaded\n";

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
		glfwCreateWindow(imageSize, imageSize, "CW3 1.7 validation", nullptr, nullptr), &glfwDestroyWindow);
	require(bool(window), "OpenGL window creation failed");
	glfwMakeContextCurrent(window.get());
	require(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(&glfwGetProcAddress)) != 0, "GLAD initialization failed");
	setup_gl_debug_output();
	glEnable(GL_FRAMEBUFFER_SRGB);
	glEnable(GL_DEPTH_TEST);

	char const* args[] = {"check_1_7"};
	RuntimeConfig config = load_configuration(1, args);
	config.features = {false,false,false,false,false,false};
	config.scene.baseSceneOBJ = fixture.objPath;
	config.scene.extraOBJ.clear();
	config.scene.instances.clear();
	config.scene.sceneAmbient = Vec3f{0.f, 0.f, 0.f};
	config.scene.sunDirection = Vec3f{0.f, 0.f, 1.f};
	config.scene.sunColor = Vec3f{0.f, 0.f, 0.f};
	Camera camera;
	camera.set_projection(make_perspective_projection(std::numbers::pi_v<float>/3.f, 1.f, 0.3f, 300.f));
	auto const lightColor = Vec3f{0.5f, 0.5f, 0.5f};
	Color actual{};
	{
		BasicRenderer renderer(config);
		actual = render_center(renderer, camera);
	}
	expect_color(actual, Color{0.f,0.f,0.f}, "no local lights");
	std::cout << "PASS 2/6: no defined local lights add no direct illumination\n";

	config.scene.lights = {{Vec3f{0.f, 0.f, 0.f}, lightColor}};
	{
		BasicRenderer renderer(config);
		actual = render_center(renderer, camera);
	}
	expect_color(actual, expected(mesh.parts[0].material, fixture.textureLinear, lightColor, 4.f), "point light at distance two");
	std::cout << "PASS 3/6: point-light diffuse and specular match inverse-square calculation\n";

	config.scene.lights = {{Vec3f{0.f, 0.f, 2.f}, lightColor}};
	{
		BasicRenderer renderer(config);
		actual = render_center(renderer, camera);
	}
	expect_color(actual, expected(mesh.parts[0].material, fixture.textureLinear, lightColor, 16.f), "point light at distance four");
	std::cout << "PASS 4/6: doubling distance reduces point-light radiance by four\n";

	config.scene.lights = {{Vec3f{0.f, 0.f, 0.f}, Vec3f{0.f,0.f,0.f}}};
	{
		BasicRenderer renderer(config);
		actual = render_center(renderer, camera);
	}
	expect_color(actual, Color{0.f,0.f,0.f}, "zero point-light color");
	std::cout << "PASS 5/6: zero point-light color contributes no illumination\n";

	config.scene.lights.clear();
	for( int i = 0; i < 6; ++i )
		config.scene.lights.push_back({Vec3f{0.f, 0.f, 0.f}, lightColor});
	Color sixLights{};
	{
		BasicRenderer renderer(config);
		sixLights = render_center(renderer, camera);
	}
	config.scene.lights.push_back({Vec3f{0.f, 0.f, 0.f}, Vec3f{1.f,1.f,1.f}});
	{
		BasicRenderer renderer(config);
		actual = render_center(renderer, camera);
	}
	expect_color(sixLights, expected(mesh.parts[0].material, fixture.textureLinear, lightColor, 4.f, 6), "six point lights");
	expect_color(actual, sixLights, "extra point light beyond the supported limit");
	std::cout << "PASS 6/6: first six point lights contribute; additional lights are ignored\n";
	OGL_CHECKPOINT_ALWAYS();
	std::cout << "ALL 1.7 CHECKS PASSED\n";
	return EXIT_SUCCESS;
}
catch( std::exception const& error )
{
	std::cerr << "FAIL: " << error.what() << '\n';
	return EXIT_FAILURE;
}

