#include "runconfig.hpp"

#include <cstdio>
#include <exception>
#include <print>

int main( int aArgc, char* aArgv[] ) try
{
	// 1.2：直接调用课程原有加载函数；本工具仅观察配置，不创建图形窗口。
	RuntimeConfig const config = load_configuration(aArgc, aArgv);
	std::print("window.width={}\nwindow.height={}\n", config.window.initialWidth, config.window.initialHeight);
	std::print("camera.fov={}\ncamera.near={}\ncamera.far={}\n", config.camera.fov, config.camera.nearDist, config.camera.farDist);
	std::print("camera.file={}\n", config.cameraFile.value_or("(none)"));
	std::print("scene.obj={}\nscene.vert={}\nscene.frag={}\n", config.scene.baseSceneOBJ, config.scene.defaultVertShader, config.scene.defaultFragShader);
	std::print("scene.ambient={},{},{}\n", config.scene.sceneAmbient.x, config.scene.sceneAmbient.y, config.scene.sceneAmbient.z);
	std::print("scene.sunDirection={},{},{}\n", config.scene.sunDirection.x, config.scene.sunDirection.y, config.scene.sunDirection.z);
	std::print("scene.sunColor={},{},{}\n", config.scene.sunColor.x, config.scene.sunColor.y, config.scene.sunColor.z);
	std::print("scene.extraObjects={}\nscene.instances={}\nscene.lights={}\n", config.scene.extraOBJ.size(), config.scene.instances.size(), config.scene.lights.size());
	for( std::size_t i = 0; i < config.scene.extraOBJ.size(); ++i )
		std::print("scene.extraOBJ[{}]={}\n", i, config.scene.extraOBJ[i]);
	for( std::size_t i = 0; i < config.scene.instances.size(); ++i )
	{
		auto const& instance = config.scene.instances[i];
		std::print("scene.instance[{}].object={}\n", i, instance.extraObjectIndex);
		std::print("scene.instance[{}].position={},{},{}\n", i, instance.position.x, instance.position.y, instance.position.z);
		std::print("scene.instance[{}].rotation={},{},{}\n", i, instance.rotationX, instance.rotationY, instance.rotationZ);
	}
	for( std::size_t i = 0; i < config.scene.lights.size(); ++i )
	{
		auto const& light = config.scene.lights[i];
		std::print("scene.light[{}].position={},{},{}\n", i, light.position.x, light.position.y, light.position.z);
		std::print("scene.light[{}].color={},{},{}\n", i, light.color.x, light.color.y, light.color.z);
	}
	std::print("scene.customModel.position={},{},{}\n", config.scene.customModel.position.x, config.scene.customModel.position.y, config.scene.customModel.position.z);
	std::print("scene.customModel.rotation={},{},{}\n", config.scene.customModel.rotationX, config.scene.customModel.rotationY, config.scene.customModel.rotationZ);
	for( std::size_t i = 0; i < config.scene.skybox.size(); ++i )
		std::print("scene.skybox[{}]={}\nscene.nightbox[{}]={}\n", i, config.scene.skybox[i], i, config.scene.nightbox[i]);
	std::print("features.skybox={}\nfeatures.reflections={}\nfeatures.dayNightCycle={}\n", config.features.skybox, config.features.reflections, config.features.dayNightCycle);
	std::print("features.customModel={}\nfeatures.dynamicReflections={}\nfeatures.waterReflections={}\n", config.features.customModel, config.features.dynamicReflections, config.features.waterReflections);
	return 0;
}
catch( std::exception const& error )
{
	std::print(stderr, "{}\n", error.what());
	return 1;
}
