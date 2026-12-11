#ifndef CW3_CUSTOM_MODEL_HPP
#define CW3_CUSTOM_MODEL_HPP

#include <array>
#include <cmath>
#include <numbers>
#include <utility>
#include <vmlib/transform3d.hpp>
#include "mesh.hpp"

namespace hut
{
inline void triangle( MeshData& mesh, MeshPart& part, Mat44f const& model,
    Vec3f a, Vec3f b, Vec3f c, Vec3f na, Vec3f nb, Vec3f nc )
{
    Mat33f const normals = mat44_to_mat33(transpose(invert(model)));
    std::array<Vec3f,3> const points{a,b,c}, directions{na,nb,nc};
    for( std::size_t i=0; i<3; ++i )
    {
        Vec4f const p = model * Vec4f{points[i].x,points[i].y,points[i].z,1.f};
        auto const index = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{p.x,p.y,p.z},normalize(normals*directions[i]),{0.f,0.f}});
        part.indices.push_back(index);
        mesh.indices.push_back(index);
    }
}
inline void face( MeshData& mesh, MeshPart& part, Mat44f const& model, Vec3f a, Vec3f b, Vec3f c )
{
    Vec3f const n = normalize(cross(b-a,c-a));
    triangle(mesh,part,model,a,b,c,n,n,n);
}
inline MeshPart material( Vec3f color )
{
    MeshPart p;
    p.material.ambient=color;
    p.material.diffuse=color;
    p.material.specular={0.06f,0.06f,0.06f};
    p.material.shininess=24.f;
    return p;
}
inline void box( MeshData& mesh, Mat44f const& model, Vec3f color )
{
    auto p=material(color);
    std::array<Vec3f,8> const v{{{-.5f,-.5f,-.5f},{.5f,-.5f,-.5f},{.5f,.5f,-.5f},{-.5f,.5f,-.5f},
        {-.5f,-.5f,.5f},{.5f,-.5f,.5f},{.5f,.5f,.5f},{-.5f,.5f,.5f}}};
    std::array<std::array<unsigned,4>,6> const faces{{{0,3,2,1},{4,5,6,7},{0,4,7,3},{1,2,6,5},{0,1,5,4},{3,7,6,2}}};
    for( auto const& f : faces )
    {
        face(mesh,p,model,v[f[0]],v[f[1]],v[f[2]]);
        face(mesh,p,model,v[f[0]],v[f[2]],v[f[3]]);
    }
    mesh.parts.push_back(std::move(p));
}
inline void roof( MeshData& mesh, Mat44f const& model, Vec3f color )
{
    auto p=material(color);

    //Constructing a roof
    std::array<Vec3f,6> const v{{{-.5f,0.f,-.5f},{.5f,0.f,-.5f},{0.f,.5f,-.5f},
        {-.5f,0.f,.5f},{.5f,0.f,.5f},{0.f,.5f,.5f}}};
    face(mesh,p,model,v[0],v[2],v[1]);
    face(mesh,p,model,v[3],v[4],v[5]);
    std::array<std::array<unsigned,4>,3> const faces{{{0,1,4,3},{0,3,5,2},{1,2,5,4}}};
    for( auto const& f : faces )
    {
        face(mesh,p,model,v[f[0]],v[f[1]],v[f[2]]);
        face(mesh,p,model,v[f[0]],v[f[2]],v[f[3]]);
    }
    mesh.parts.push_back(std::move(p));
}
inline void cylinder( MeshData& mesh, Mat44f const& model, Vec3f color )
{
    auto p=material(color);
    constexpr unsigned sides=24;
    for( unsigned i=0; i<sides; ++i )
    {
        float const a=2.f*std::numbers::pi_v<float>*float(i)/float(sides);
        float const b=2.f*std::numbers::pi_v<float>*float(i+1)/float(sides);
        Vec3f const na{std::cos(a),0.f,std::sin(a)}, nb{std::cos(b),0.f,std::sin(b)};
        Vec3f const a0{na.x*.5f,-.5f,na.z*.5f}, a1{na.x*.5f,.5f,na.z*.5f};
        Vec3f const b0{nb.x*.5f,-.5f,nb.z*.5f}, b1{nb.x*.5f,.5f,nb.z*.5f};
        triangle(mesh,p,model,a0,a1,b1,na,na,nb);
        triangle(mesh,p,model,a0,b1,b0,na,nb,nb);
        face(mesh,p,model,{0.f,.5f,0.f},b1,a1);
        face(mesh,p,model,{0.f,-.5f,0.f},a0,b0);
    }
    mesh.parts.push_back(std::move(p));
}
inline MeshData create()
{
    MeshData m;
    Vec3f const cream{.85f,.74f,.48f}, timber{.68f,.24f,.12f}, tiles{.65f,.12f,.07f};
    Vec3f const trim{.93f,.9f,.72f}, glass{.18f,.58f,.72f};
    auto place=[](Vec3f p,Vec3f s) { return make_translation(p)*make_scaling(s.x,s.y,s.z); };
    box(m,place({0.f,.06f,0.f},{1.4f,.12f,1.1f}),cream);
    Mat44f const wall = make_translation({0.f,.62f,0.f});
    box(m,wall*make_scaling(1.2f,1.f,.9f),timber);

    //The roof uses the wall coordinates as its parent transformation; finally, the entire small house is positioned and rotated via 'scene.customModel'
    roof(m,wall*make_translation({0.f,.5f,0.f})*make_scaling(1.5f,.8f,1.15f),tiles);
    cylinder(m,place({.35f,1.46f,-.2f},{.16f,.55f,.16f})*make_rotation_y(.2f),cream);
    box(m,place({0.f,.10f,.67f},{.85f,.16f,.5f}),cream);
    box(m,place({0.f,1.0f,.63f},{.95f,.10f,.65f})*make_rotation_x(-.09f),tiles);
    for( float x : {-.36f,.36f} )
        cylinder(m,place({x,.56f,.85f},{.065f,.82f,.065f}),trim);
    box(m,place({0.f,.44f,.463f},{.30f,.65f,.035f}),cream);
    box(m,place({-.40f,.72f,.468f},{.25f,.29f,.045f}),trim);
    box(m,place({-.40f,.72f,.495f},{.19f,.23f,.015f}),glass);
    for( float x : {-.614f,.614f} )
    {
        box(m,place({x,.71f,-.05f},{.04f,.36f,.40f}),trim);
        box(m,place({x*1.025f,.71f,-.05f},{.012f,.29f,.32f}),glass);
    }
    return m;
}
}
#endif
