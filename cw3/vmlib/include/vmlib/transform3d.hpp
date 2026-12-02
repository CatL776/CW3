#ifndef TRANSFORM3D_HPP_5737C400_DBBB_49FA_B38A_80BC455B1D68
#define TRANSFORM3D_HPP_5737C400_DBBB_49FA_B38A_80BC455B1D68

// SOLUTION_TAGS: gl-(ex-[3456]|cw-3)

#include "stdtypes.hpp"

#include <cmath>

//Matrices are stored in row-major order and operate on column vectors
//Rotation angles are expressed in radians, with the positive direction following the right-hand rule
inline
Mat44f make_rotation_x( float aAngle ) noexcept
{
	float const c = std::cos( aAngle );
	float const s = std::sin( aAngle );
	return Mat44f{ {
		1.f, 0.f, 0.f, 0.f,
		0.f,   c,  -s, 0.f,
		0.f,   s,   c, 0.f,
		0.f, 0.f, 0.f, 1.f
	} };
}

inline
Mat44f make_rotation_y( float aAngle ) noexcept
{
	float const c = std::cos( aAngle );
	float const s = std::sin( aAngle );
	return Mat44f{ {
		  c, 0.f,   s, 0.f,
		0.f, 1.f, 0.f, 0.f,
		 -s, 0.f,   c, 0.f,
		0.f, 0.f, 0.f, 1.f
	} };
}

inline
Mat44f make_rotation_z( float aAngle ) noexcept
{
	float const c = std::cos( aAngle );
	float const s = std::sin( aAngle );
	return Mat44f{ {
		  c,  -s, 0.f, 0.f,
		  s,   c, 0.f, 0.f,
		0.f, 0.f, 1.f, 0.f,
		0.f, 0.f, 0.f, 1.f
	} };
}

inline
Mat44f make_translation( Vec3f aTranslation ) noexcept
{
	//Placing the translation component in the last column affects points (w=1) but does not affect directions (w=0)
	return Mat44f{ {
		1.f, 0.f, 0.f, aTranslation.x,
		0.f, 1.f, 0.f, aTranslation.y,
		0.f, 0.f, 1.f, aTranslation.z,
		0.f, 0.f, 0.f, 1.f
	} };
}

inline
Mat44f make_scaling( float aSX, float aSY, float aSZ ) noexcept
{
	//Scale the three coordinate axes individually, while keeping the w coordinate unchanged
	return Mat44f{ {
		aSX, 0.f, 0.f, 0.f,
		0.f, aSY, 0.f, 0.f,
		0.f, 0.f, aSZ, 0.f,
		0.f, 0.f, 0.f, 1.f
	} };
}

inline
Mat44f make_perspective_projection( float aFovInRadians, float aAspect, float aNear, float aFar ) noexcept
{
	//Vertical field of view. Aspect ratio = width/height; the camera faces the -z direction, and both near and far distances are positive values.
	float const f = 1.f / std::tan( aFovInRadians * 0.5f );
	float const range = aFar - aNear;
	//The near clipping plane is mapped to z=-1, and the far clipping plane is mapped to z=+1
	return Mat44f{ {
		f / aAspect, 0.f, 0.f, 0.f,
		0.f, f, 0.f, 0.f,
		0.f, 0.f, -(aFar + aNear) / range, -(2.f * aFar * aNear) / range,
		0.f, 0.f, -1.f, 0.f
	} };
}

inline
Mat33f mat44_to_mat33( Mat44f const& aM )
{
	//Extract only the top-left 3x3 submatrix
	Mat33f ret{};
	for( std::size_t row = 0; row < 3; ++row )
		for( std::size_t col = 0; col < 3; ++col )
			ret[row,col] = aM[row,col];
	return ret;
}

#endif // TRANSFORM3D_HPP_5737C400_DBBB_49FA_B38A_80BC455B1D68
