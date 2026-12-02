from pathlib import Path
root = Path('/workspaces/CW3/cw3')

files = {
'cw3/mesh.hpp': r'''#ifndef CW3_MESH_HPP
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
	// Kept as first-part compatibility data for the 1.4/1.5 checks.
	std::string diffuseTexturePath;
	MeshMaterial material;
};

MeshData load_obj_mesh( std::string const& aPath );

#endif // CW3_MESH_HPP
''',
'cw3/mesh.cpp': r'''#include "mesh.hpp"

#include <cmath>
#include <filesystem>
#include <limits>
#include <unordered_map>

#include <rapidobj/rapidobj.hpp>
#include <support/error.hpp>

namespace
{
	struct VertexKey
	{
		int position;
		int texcoord;
		int normal;
		bool operator==( VertexKey const& ) const = default;
	};

	struct VertexKeyHash
	{
		std::size_t operator()( VertexKey const& aKey ) const noexcept
		{
			std::size_t hash = std::hash<int>{}(aKey.position);
			hash ^= std::hash<int>{}(aKey.texcoord) + 0x9e3779b9u + (hash << 6) + (hash >> 2);
			hash ^= std::hash<int>{}(aKey.normal) + 0x9e3779b9u + (hash << 6) + (hash >> 2);
			return hash;
		}
	};

	MeshMaterial to_material( rapidobj::Material const& aMaterial )
	{
		MeshMaterial material{
			{aMaterial.ambient[0], aMaterial.ambient[1], aMaterial.ambient[2]},
			{aMaterial.diffuse[0], aMaterial.diffuse[1], aMaterial.diffuse[2]},
			{aMaterial.specular[0], aMaterial.specular[1], aMaterial.specular[2]},
			aMaterial.shininess
		};
		for( auto const* channel : {&material.ambient, &material.diffuse, &material.specular} )
			for( std::size_t axis = 0; axis < 3; ++axis )
				if( !std::isfinite((*channel)[axis]) )
					throw Error("OBJ material contains a non-finite color");
		if( !std::isfinite(material.shininess) || material.shininess < 0.f )
			throw Error("OBJ material contains an invalid shininess");
		return material;
	}
}

MeshData load_obj_mesh( std::string const& aPath )
{
	// 1.3：使用课程提供的 rapidobj 读取 OBJ、材质和三角形数据。
	auto result = rapidobj::ParseFile(aPath);
	if( result.error )
		throw Error("Unable to load OBJ '{}': {} (line {})", aPath, result.error.code.message(), result.error.line_num);
	if( !rapidobj::Triangulate(result) )
		throw Error("Unable to triangulate OBJ '{}': {}", aPath, result.error.code.message());

	std::size_t count = 0;
	for( auto const& shape : result.shapes )
		count += shape.mesh.indices.size();
	if( count == 0 || count > std::size_t(std::numeric_limits<int>::max()) )
		throw Error("OBJ '{}' has an empty or unsupported triangle index count: {}", aPath, count);

	MeshData mesh;
	mesh.indices.reserve(count);
	mesh.vertices.reserve(result.attributes.positions.size() / 3);
	std::unordered_map<int, std::size_t> partLookup;
	std::unordered_map<VertexKey, std::uint32_t, VertexKeyHash> shared;
	shared.reserve(result.attributes.positions.size() / 3);

	auto partFor = [&]( int aMaterialId ) -> MeshPart&
	{
		auto const found = partLookup.find(aMaterialId);
		if( found != partLookup.end() ) return mesh.parts[found->second];
		MeshPart part;
		if( aMaterialId >= 0 )
		{
			if( std::size_t(aMaterialId) >= result.materials.size() )
				throw Error("OBJ '{}' contains an out-of-range material index", aPath);
			auto const& source = result.materials[std::size_t(aMaterialId)];
			part.material = to_material(source);
			if( !source.diffuse_texname.empty() )
				part.diffuseTexturePath = (std::filesystem::path(aPath).parent_path() / source.diffuse_texname).lexically_normal().string();
		}
		auto const partIndex = mesh.parts.size();
		mesh.parts.push_back(std::move(part));
		partLookup.emplace(aMaterialId, partIndex);
		return mesh.parts[partIndex];
	};

	for( auto const& shape : result.shapes )
	{
		std::size_t faceStart = 0;
		for( std::size_t face = 0; face < shape.mesh.num_face_vertices.size(); ++face )
		{
			if( shape.mesh.num_face_vertices[face] != 3 )
				throw Error("OBJ '{}' contains a non-triangle after triangulation", aPath);
			int const materialId = face < shape.mesh.material_ids.size() ? shape.mesh.material_ids[face] : -1;
			auto& part = partFor(materialId);
			for( std::size_t localCorner = 0; localCorner < 3; ++localCorner )
			{
				std::size_t const corner = faceStart + localCorner;
				auto const& index = shape.mesh.indices[corner];
				if( index.position_index < 0 || index.normal_index < 0 )
					throw Error("OBJ '{}' requires position and normal indices for every triangle corner", aPath);
				if( !part.diffuseTexturePath.empty() && index.texcoord_index < 0 )
					throw Error("OBJ '{}' references a diffuse texture but a triangle has no texture coordinate", aPath);
				if( index.texcoord_index < -1 )
					throw Error("OBJ '{}' contains an invalid texture-coordinate index", aPath);
				auto const position = std::size_t(index.position_index) * 3;
				auto const normal = std::size_t(index.normal_index) * 3;
				auto const texcoord = index.texcoord_index < 0 ? 0 : std::size_t(index.texcoord_index) * 2;
				if( position + 2 >= result.attributes.positions.size() || normal + 2 >= result.attributes.normals.size()
					|| (index.texcoord_index >= 0 && texcoord + 1 >= result.attributes.texcoords.size()) )
					throw Error("OBJ '{}' contains an out-of-range position, normal or texture-coordinate index", aPath);

				// 1.4/1.6：位置、法线或 UV 不同的角点分别保存，保留接缝。
				VertexKey const key{ index.position_index, index.texcoord_index, index.normal_index };
				bool const canShare = result.attributes.normals[normal] != 0.f
					|| result.attributes.normals[normal+1] != 0.f || result.attributes.normals[normal+2] != 0.f;
				auto const found = shared.find(key);
				if( canShare && found != shared.end() )
				{
					mesh.indices.push_back(found->second);
					part.indices.push_back(found->second);
					continue;
				}

				MeshVertex vertex{
					{ result.attributes.positions[position], result.attributes.positions[position+1], result.attributes.positions[position+2] },
					{ result.attributes.normals[normal], result.attributes.normals[normal+1], result.attributes.normals[normal+2] },
					index.texcoord_index < 0 ? Vec2f{} : Vec2f{result.attributes.texcoords[texcoord], result.attributes.texcoords[texcoord+1]}
				};
				for( std::size_t axis = 0; axis < 3; ++axis )
					if( !std::isfinite(vertex.position[axis]) || !std::isfinite(vertex.normal[axis]) )
						throw Error("OBJ '{}' contains a non-finite position or normal", aPath);
				if( !std::isfinite(vertex.texcoord.x) || !std::isfinite(vertex.texcoord.y) )
					throw Error("OBJ '{}' contains a non-finite texture coordinate", aPath);
				// 1.3：课程地形的零法线用所在三角形的几何法线补齐。
				if( dot(vertex.normal, vertex.normal) <= 0.f )
				{
					auto positionAt = [&]( std::size_t aCorner ) -> Vec3f
					{
						int const indexAt = shape.mesh.indices[aCorner].position_index;
						auto const offset = std::size_t(indexAt) * 3;
						return Vec3f{result.attributes.positions[offset], result.attributes.positions[offset+1], result.attributes.positions[offset+2]};
					};
					Vec3f const a = positionAt(faceStart);
					Vec3f const geometric = cross(positionAt(faceStart+1) - a, positionAt(faceStart+2) - a);
					vertex.normal = dot(geometric, geometric) > 0.f ? normalize(geometric) : Vec3f{0.f, 1.f, 0.f};
				}
				auto const vertexIndex = static_cast<std::uint32_t>(mesh.vertices.size());
				mesh.vertices.push_back(vertex);
				if( canShare ) shared.emplace(key, vertexIndex);
				mesh.indices.push_back(vertexIndex);
				part.indices.push_back(vertexIndex);
			}
			faceStart += 3;
		}
	}
	if( mesh.parts.empty() )
		throw Error("OBJ '{}' contains no material parts", aPath);
	mesh.material = mesh.parts.front().material;
	mesh.diffuseTexturePath = mesh.parts.front().diffuseTexturePath;
	return mesh;
}
''',
}
for relative, content in files.items():
    (root / relative).write_text(content, encoding='utf-8')
    print(f'Wrote {root / relative}')

