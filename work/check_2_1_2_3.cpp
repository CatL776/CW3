#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <stb_image_write.h>

#include <array>
#include <cmath>
#include <cstdlib>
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
#include "environment.hpp"
#include "input.hpp"
#include "mesh.hpp"
#include "renderer.hpp"
#include "runconfig.hpp"

namespace
{
	constexpr int size = 256;
	using Color = std::array<int, 3>;
	using Pixels = std::vector<unsigned char>;
	constexpr std::array<Color, 6> dayColors{{{255,0,0},{0,255,0},{0,0,255},{255,255,0},{255,0,255},{0,255,255}}};
	constexpr std::array<Color, 6> nightColors{{{0,0,255},{255,0,0},{0,255,0},{0,0,255},{0,255,255},{255,0,255}}};

	void require( bool condition, std::string const& message )
	{
		if( !condition ) throw std::runtime_error(message);
	}
	void near( double actual, double expected, std::string const& message )
	{
		require(std::abs(actual-expected) < 1e-5, message + ": expected " + std::to_string(expected) + ", got " + std::to_string(actual));
	}

	struct GLFWCleanup { ~GLFWCleanup() { glfwTerminate(); } };
	struct Fixture
	{
		std::filesystem::path directory = std::filesystem::temp_directory_path() / "cw3-check-advanced";
		std::array<std::string, 6> day{}, night{};
		std::string hidden, mirror, matte, mixed;
		Fixture()
		{
			std::filesystem::create_directories(directory);
			for( std::size_t i = 0; i < 6; ++i )
			{
				for( bool isNight : {false,true} )
				{
					auto const path = directory / ((isNight ? "night" : "day") + std::to_string(i) + ".ppm");
					auto const& color = isNight ? nightColors[i] : dayColors[i];
					std::ofstream f(path, std::ios::binary);
					f << "P6\n4 4\n255\n";
					for( int j = 0; j < 16; ++j )
						for( int channel : color ) f.put(static_cast<char>(channel));
					require(bool(f), "Writing cubemap fixture");
					(isNight ? night : day)[i] = path.string();
				}
			}
			std::ofstream mtl(directory / "material.mtl");
			mtl << "newmtl Mirror\nKa 0 0 0\nKd 0 0 0\nKs 0.25 0.5 0.75\nNs 16\nillum 8\n"
				"newmtl Matte\nKa 0 0 0\nKd 0 0 0\nKs 0.25 0.5 0.75\nNs 16\nillum 2\n"
				"newmtl Sun\nKa 0 0 0\nKd 0.5 0.5 0.5\nKs 0 0 0\nNs 16\nillum 2\n";
			require(bool(mtl), "Writing material fixture");
			hidden = write_obj("hidden.obj", "Matte", 100.f);
			mirror = write_obj("mirror.obj", "Mirror", 0.f);
			matte = write_obj("matte.obj", "Matte", 0.f);
			mixed = (directory / "mixed.obj").string();
			std::ofstream f(mixed);
			f << "mtllib material.mtl\nv -1 -1 -2\nv 1 -1 -2\nv 1 1 -2\nv -1 1 -2\nvn 0 0 1\n"
				"usemtl Matte\nf 1//1 2//1 3//1\nusemtl Mirror\nf 1//1 3//1 4//1\n";
			require(bool(f), "Writing mixed material fixture");
		}
		std::string write_obj( char const* name, char const* material, float y ) const
		{
			auto const path = directory / name;
			std::ofstream f(path);
			f << "mtllib material.mtl\nv -1 " << y-1.f << " -2\nv 1 " << y-1.f << " -2\nv 1 " << y+1.f
				<< " -2\nv -1 " << y+1.f << " -2\nvn 0 0 1\nusemtl " << material << "\nf 1//1 2//1 3//1\nf 1//1 3//1 4//1\n";
			require(bool(f), "Writing mesh fixture");
			return path.string();
		}
		~Fixture() { std::error_code ec; std::filesystem::remove_all(directory, ec); }
	};

	Camera camera()
	{
		Camera c;
		c.set_projection(make_perspective_projection(std::numbers::pi_v<float>/3.f, 1.f, 0.3f, 300.f));
		return c;
	}
	RuntimeConfig config( Fixture const& f )
	{
		char const* args[] = {"check-advanced"};
		auto c = load_configuration(1, args);
		c.scene.baseSceneOBJ = f.hidden;
		c.scene.extraOBJ.clear();
		c.scene.instances.clear();
		c.scene.lights.clear();
		c.scene.sceneAmbient = Vec3f{};
		c.scene.sunColor = Vec3f{};
		c.scene.skybox = f.day;
		c.scene.nightbox = f.night;
		c.features = {false,false,false,false,false,false};
		return c;
	}
	Pixels render( BasicRenderer const& r, Camera const& c, int width=size, int height=size )
	{
		glViewport(0,0,width,height);
		glClearColor(0.f,0.f,0.f,1.f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		r.draw(c);
		Pixels data(std::size_t(width)*std::size_t(height)*3);
		glReadBuffer(GL_BACK);
		glPixelStorei(GL_PACK_ALIGNMENT,1);
		glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,data.data());
		OGL_CHECKPOINT_ALWAYS();
		return data;
	}
	Color sample( Pixels const& data, int x=size/2, int y=size/2 )
	{
		auto const offset = (std::size_t(y)*size+std::size_t(x))*3;
		return {data[offset],data[offset+1],data[offset+2]};
	}
	void expect( Color actual, Color expected, std::string const& label )
	{
		for( std::size_t i=0; i<3; ++i )
			require(std::abs(actual[i]-expected[i]) <= 3, label+" channel "+std::to_string(i)+": expected "+std::to_string(expected[i])+", got "+std::to_string(actual[i]));
	}
	int encode( float linear )
	{
		float const v = linear <= 0.0031308f ? 12.92f*linear : 1.055f*std::pow(linear,1.f/2.4f)-0.055f;
		return int(std::round(std::clamp(v,0.f,1.f)*255.f));
	}
	Color mix_color( Color a, Color b, float weight, bool reflective=false )
	{
		Color value{};
		for( std::size_t i=0;i<3;++i )
		{
			float x = (float(a[i])/255.f)*(1.f-weight)+(float(b[i])/255.f)*weight;
			if( reflective ) x *= float(i+1)*0.25f;
			value[i] = encode(x);
		}
		return value;
	}
	void save( Pixels const& data, std::string const& name, int width=size, int height=size )
	{
		std::filesystem::create_directories("../work/previews_2_1_2_3");
		auto const file = "../work/previews_2_1_2_3/"+name;
		stbi_flip_vertically_on_write(1);
		require(stbi_write_png(file.c_str(),width,height,3,data.data(),width*3) != 0, "Saving preview");
		stbi_write_jpg((file+".jpg").c_str(),width,height,3,data.data(),65);
	}
}

int main() try
{
	Fixture f;
	require(glfwInit()==GLFW_TRUE,"GLFW initialization");
	GLFWCleanup cleanup;
	glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
	glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT,GLFW_TRUE);
	glfwWindowHint(GLFW_SRGB_CAPABLE,GLFW_TRUE);
	std::unique_ptr<GLFWwindow,decltype(&glfwDestroyWindow)> window(glfwCreateWindow(1280,720,"Advanced tests",nullptr,nullptr),&glfwDestroyWindow);
	require(bool(window),"OpenGL window");
	glfwMakeContextCurrent(window.get());
	require(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(&glfwGetProcAddress))!=0,"GLAD load");
	setup_gl_debug_output();
	glEnable(GL_FRAMEBUFFER_SRGB);
	glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
	glEnable(GL_DEPTH_TEST);
	auto c = camera();

	{
		auto cfg = config(f);
		cfg.scene.skybox.fill("/missing-day");
		cfg.scene.nightbox.fill("/missing-night");
		BasicRenderer r(cfg);
		r.update(30.f,false);
		expect(sample(render(r,c)),{0,0,0},"Disabled environment");
		near(r.hour(),12.0,"Disabled clock");
	}
	std::cout << "PASS 1/10: disabled features skip cubemap loading, drawing and clock animation\n";

	{
		auto cfg = config(f);
		cfg.features.skybox = true;
		cfg.scene.nightbox.fill("/missing-night");
		BasicRenderer r(cfg);
		auto reference = render(r,c);
		expect(sample(reference),dayColors[5],"Forward sky face -Z");
		Camera moved=c;
		moved.move(Vec3f{10000.f,20000.f,-10000.f});
		require(render(r,moved)==reference,"Sky must be invariant under translation");
		for( std::size_t i=0;i<6;++i )
		{
			auto view = camera();
			view.set_mouse_sensitivity(1.f);
			float const halfPi=std::numbers::pi_v<float>/2.f;
			if(i==0) view.orient(halfPi,0.f);
			if(i==1) view.orient(-halfPi,0.f);
			if(i==2) view.orient(0.f,-halfPi);
			if(i==3) view.orient(0.f,halfPi);
			if(i==4) view.orient(std::numbers::pi_v<float>,0.f);
			expect(sample(render(r,view)),dayColors[i],"Cubemap face "+std::to_string(i));
		}
		GLint depthFunc=0;
		GLboolean depthMask=GL_FALSE;
		glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);
		glGetBooleanv(GL_DEPTH_WRITEMASK,&depthMask);
		require(depthFunc==GL_LESS && depthMask==GL_TRUE,"Sky must restore depth state");
		require(glIsEnabled(GL_TEXTURE_CUBE_MAP_SEAMLESS)==GL_TRUE,"Seamless cubemap must remain enabled");
		save(reference,"six-face-sky.png");
	}
	std::cout << "PASS 2/10: all six cube faces, infinite sky distance and depth-state restoration\n";

	{
		auto cfg=config(f);
		cfg.scene.baseSceneOBJ=f.mirror;
		cfg.features.skybox=true;
		BasicRenderer r(cfg);
		expect(sample(render(r,c)),{0,0,0},"Reflection disabled on illum=8");
		cfg.features.reflections=true;
		BasicRenderer reflective(cfg);
		expect(sample(render(reflective,c)),mix_color(dayColors[4],nightColors[4],0.f,true),"Reflection multiplied by Ks");
		expect(sample(render(reflective,c),2,2),dayColors[5],"Sky behind opaque reflection mesh");
		cfg.scene.baseSceneOBJ=f.matte;
		BasicRenderer matte(cfg);
		expect(sample(render(matte,c)),{0,0,0},"illum=2 must not reflect");
		cfg.scene.baseSceneOBJ=f.mixed;
		BasicRenderer mixed(cfg);
		expect(sample(render(mixed,c),90,166),mix_color(dayColors[4],nightColors[4],0.f,true),"Per-part illum=8");
		expect(sample(render(mixed,c),166,90),{0,0,0},"Per-part illum=2");
		cfg.features.skybox=false;
		cfg.scene.baseSceneOBJ=f.mirror;
		BasicRenderer reflectionOnly(cfg);
		expect(sample(render(reflectionOnly,c)),mix_color(dayColors[4],nightColors[4],0.f,true),"Reflection independent of sky drawing");
		expect(sample(render(reflectionOnly,c),2,2),{0,0,0},"Sky disabled with reflections enabled");
	}
	std::cout << "PASS 3/10: reflection direction, Ks, illum per part and independent reflection/sky switches\n";

	for( auto const& [hour,weight] : std::array<std::pair<double,float>,10>{{
		{0,1},{4,1},{7,0.5f},{10,0},{12,0},{16,0},{19,0.5f},{22,1},{24,1},{-5,0.5f}}} )
		near(DayNightClock::night_weight(hour),weight,"Day/night blend interval");
	DayNightClock clock;
	clock.advance(15.f,false);
	near(clock.hour(),0.0,"Half cycle advances twelve hours");
	near(clock.sunlight(),0.0,"No sun at midnight");
	clock.advance(15.f,false);
	near(clock.hour(),12.0,"Thirty-second period");
	near(clock.sun_direction(Vec3f{0.f,1.f,0.f}).y,1.f,"Noon sun passes overhead");
	clock.advance(100.f,true);
	near(clock.hour(),12.0,"Paused clock");
	std::cout << "PASS 4/10: exact blend boundaries, thirty-second cycle and overhead sun trajectory\n";

	{
		auto cfg=config(f);
		cfg.features.skybox=true;
		cfg.features.reflections=true;
		cfg.features.dayNightCycle=true;
		cfg.scene.baseSceneOBJ=f.mirror;
		BasicRenderer r(cfg);
		r.update(8.75f,false); // 12 -> 19
		near(r.hour(),19.0,"Dusk time");
		auto dusk=render(r,c);
		expect(sample(dusk),mix_color(dayColors[4],nightColors[4],0.5f,true),"Dusk reflection blending");
		expect(sample(dusk,2,2),mix_color(dayColors[5],nightColors[5],0.5f),"Dusk sky blending");
		r.update(3.75f,false); // 19 -> 22
		auto night=render(r,c);
		expect(sample(night),mix_color(dayColors[4],nightColors[4],1.f,true),"Night reflection");
		expect(sample(night,2,2),nightColors[5],"Night sky");
		r.update(7.5f,false); // 22 -> 04
		expect(sample(render(r,c),2,2),nightColors[5],"04:00 sky");
		r.update(3.75f,false); // 04 -> 07
		expect(sample(render(r,c),2,2),mix_color(dayColors[5],nightColors[5],0.5f),"Dawn interpolation");
		r.update(3.75f,false); // 07 -> 10
		expect(sample(render(r,c),2,2),dayColors[5],"10:00 day sky");
	}
	std::cout << "PASS 5/10: synchronized sky/reflection mixing at dusk, night and dawn\n";

	{
		auto cfg=config(f);
		cfg.features.skybox=true;
		cfg.features.dayNightCycle=true;
		BasicRenderer r(cfg);
		InputState state;
		require(process_key(state,GLFW_KEY_P,GLFW_PRESS,window.get()),"P press consumed");
		r.update(15.f,state.dayNightPaused);
		near(r.hour(),12.0,"P pauses actual renderer clock");
		process_key(state,GLFW_KEY_P,GLFW_REPEAT,window.get());
		require(state.dayNightPaused,"P repeat must not toggle");
		process_key(state,GLFW_KEY_P,GLFW_RELEASE,window.get());
		require(state.dayNightPaused,"P release must not toggle");
		state.cameraActive=true;
		process_key(state,GLFW_KEY_W,GLFW_PRESS,window.get());
		auto moving=camera();
		update_from_input(state,moving,1.f);
		require(moving.world_to_camera()[2,3]!=0.f,"Camera movement works while time is paused");
		process_key(state,GLFW_KEY_P,GLFW_PRESS,window.get());
		r.update(15.f,state.dayNightPaused);
		near(r.hour(),0.0,"Second P resumes");
	}
	std::cout << "PASS 6/10: real P handler pauses/resumes, ignores repeat and preserves camera movement\n";

	{
		auto cfg=config(f);
		cfg.scene.baseSceneOBJ=f.write_obj("sun.obj","Sun",0.f);
		cfg.scene.sunColor=Vec3f{1.f,1.f,1.f};
		cfg.features.dayNightCycle=true;
		{
			auto path=std::filesystem::path(cfg.scene.baseSceneOBJ);
			std::ifstream source(path);
			std::string contents((std::istreambuf_iterator<char>(source)),{});
			auto const pos=contents.find("vn 0 0 1");
			require(pos!=std::string::npos,"Sun fixture normal");
			contents.replace(pos,8,"vn 0 1 0");
			std::ofstream destination(path);
			destination << contents;
		}
		BasicRenderer r(cfg);
		auto const before=render(r,c);
		expect(sample(before),{encode(0.5f),encode(0.5f),encode(0.5f)},"Sun overhead at noon");
		r.update(15.f,false);
		expect(sample(render(r,c)),{0,0,0},"Night removes directional sun");
	}
	std::cout << "PASS 7/10: day/night sunlight shuts off below the horizon\n";

	{
		char const* args[]={"check-advanced","--scene=assets/cw3/reflect.scene"};
		auto cfg=load_configuration(2,args);
		BasicRenderer r(cfg);
		auto view=camera();
		view.move(Vec3f{0.f,-2.f,-3.f});
		auto image=render(r,view);
		require(sample(image)!=Color{0,0,0},"Course reflect.scene sphere visible");
		save(image,"reflect-scene.png");
	}
	std::cout << "PASS 8/10: provided reflect.scene renders the reflective sphere\n";

	{
		char const* args[]={"check-advanced"};
		auto cfg=load_configuration(1,args);
		BasicRenderer r(cfg);
		auto view=camera();
		view.load_from_file("assets/cw3/hut1280x720.camera");
		save(render(r,view,1280,720),"terrain-noon.png",1280,720);
		r.update(8.75f,false);
		save(render(r,view,1280,720),"terrain-dusk.png",1280,720);
		r.update(6.25f,false);
		save(render(r,view,1280,720),"terrain-night.png",1280,720);
	}
	std::cout << "PASS 9/10: real terrain/car previews at noon, dusk and midnight\n";
	OGL_CHECKPOINT_ALWAYS();
	std::cout << "PASS 10/10: shader compilation, drawing and destruction without OpenGL errors\nALL 2.1-2.3 CHECKS PASSED\n";
	return EXIT_SUCCESS;
}
catch( std::exception const& e )
{
	std::cerr << "FAIL: " << e.what() << '\n';
	return EXIT_FAILURE;
}

