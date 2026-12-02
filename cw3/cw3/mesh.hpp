#ifndef CW3_MESH_HPP
#define CW3_MESH_HPP

#include <cstdint>
#include <string>
#include <vector>

#include <vmlib/stdtypes.hpp>

struct MeshVertex
{
	Vec3f position;
	Vec3f normal;
	Vec2f texcoord;
};

struct MeshMaterial
{
	Vec3f ambient{0.f, 0.f, 0.f};
	Vec3f diffuse{1.f, 1.f, 1.f};
	Vec3f specular{0.f, 0.f, 0.f};
	float shininess = 1.f;
	int illum = 2;
};

struct MeshPart
{
	std::vector<std::uint32_t> indices;
	MeshMaterial material;
	std::string diffuseTexturePath;
};

struct MeshData
{
	std::vector<MeshVertex> vertices;
	std::vector<std::uint32_t> indices;
	std::vector<MeshPart> parts;
	//Kept as first-part compatibility data for the 1.4 and 1.5 checks
	std::string diffuseTexturePath;
	MeshMaterial material;
};

MeshData load_obj_mesh( std::string const& aPath );

#endif
