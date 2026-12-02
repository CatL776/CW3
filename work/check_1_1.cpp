#include <vmlib/transform3d.hpp>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string>

namespace
{
	void expect_near( float aActual, float aExpected, char const* aLabel )
	{
		if( !std::isfinite(aActual) || std::abs(aActual - aExpected) > 2e-5f )
			throw std::runtime_error( std::string(aLabel) + ": expected "
				+ std::to_string(aExpected) + ", got " + std::to_string(aActual) );
	}

	void expect_vector( Vec4f aActual, Vec4f aExpected, char const* aLabel )
	{
		for( std::size_t i = 0; i < 4; ++i )
			expect_near( aActual[i], aExpected[i], aLabel );
	}

	void expect_identity( Mat44f const& aMatrix, char const* aLabel )
	{
		for( std::size_t row = 0; row < 4; ++row )
			for( std::size_t col = 0; col < 4; ++col )
				expect_near( aMatrix[row,col], row == col ? 1.f : 0.f, aLabel );
	}

	Vec4f project( Mat44f const& aProjection, Vec4f aPoint )
	{
		Vec4f const clip = aProjection * aPoint;
		if( clip.w <= 0.f )
			throw std::runtime_error( "A point in front of the camera must have positive clip w" );
		return clip / clip.w;
	}
}

int main() try
{
	float const pi = std::numbers::pi_v<float>;
	float const quarter = pi / 2.f;
	Vec4f const point{ 1.f, 2.f, 3.f, 1.f };

	// 用已知坐标验证正负旋转方向，而不是只检查矩阵中的数字。
	expect_vector( make_rotation_x(quarter) * Vec4f{0.f, 1.f, 0.f, 1.f},
		Vec4f{0.f, 0.f, 1.f, 1.f}, "X rotation +90 degrees" );
	expect_vector( make_rotation_y(quarter) * Vec4f{0.f, 0.f, 1.f, 1.f},
		Vec4f{1.f, 0.f, 0.f, 1.f}, "Y rotation +90 degrees" );
	expect_vector( make_rotation_z(quarter) * Vec4f{1.f, 0.f, 0.f, 1.f},
		Vec4f{0.f, 1.f, 0.f, 1.f}, "Z rotation +90 degrees" );
	expect_vector( make_rotation_z(-quarter) * Vec4f{1.f, 0.f, 0.f, 1.f},
		Vec4f{0.f, -1.f, 0.f, 1.f}, "Z rotation -90 degrees" );
	std::cout << "PASS 1/8: rotation directions\n";

	for( auto rotate : { &make_rotation_x, &make_rotation_y, &make_rotation_z } )
	{
		expect_identity( rotate(0.f), "zero rotation" );
		expect_identity( rotate(2.f*pi), "full turn" );
		for( float angle : { -2.1f, 0.37f, 1.8f } )
		{
			Mat44f const r = rotate(angle);
			expect_identity( transpose(r) * r, "rotation preserves lengths and angles" );
			expect_identity( rotate(-angle) * r, "inverse rotation" );
		}
	}
	std::cout << "PASS 2/8: rotation identities and arbitrary angles\n";

	Mat44f const translation = make_translation( Vec3f{3.f, -2.f, 5.f} );
	expect_vector( translation * point, Vec4f{4.f, 0.f, 8.f, 1.f}, "translated point" );
	expect_vector( translation * Vec4f{1.f, 2.f, 3.f, 0.f},
		Vec4f{1.f, 2.f, 3.f, 0.f}, "translation leaves directions unchanged" );
	expect_identity( make_translation(Vec3f{}), "zero translation" );
	std::cout << "PASS 3/8: translation of points and directions\n";

	expect_vector( make_scaling(2.f, -3.f, 0.5f) * point,
		Vec4f{2.f, -6.f, 1.5f, 1.f}, "non-uniform scaling" );
	expect_vector( make_scaling(0.f, 2.f, 1.f) * point,
		Vec4f{0.f, 4.f, 3.f, 1.f}, "zero scaling" );
	expect_identity( make_scaling(1.f, 1.f, 1.f), "unit scaling" );
	std::cout << "PASS 4/8: non-uniform, negative and zero scaling\n";

	// 列向量从右往左应用变换：先缩放，再旋转，最后平移。
	Mat44f const model = translation * make_rotation_z(quarter) * make_scaling(2.f, 3.f, 4.f);
	expect_vector( model * Vec4f{1.f, 0.f, 0.f, 1.f},
		Vec4f{3.f, 0.f, 5.f, 1.f}, "transform composition order" );
	expect_identity( invert(model) * model, "imported matrix inverse" );
	std::cout << "PASS 5/8: composition and imported matrix operations\n";

	// 检查透视除法后的裁剪边界，可发现深度符号和宽高比错误。
	for( float aspect : { 1.f, 16.f/9.f, 9.f/16.f } )
		for( float fov : { pi/3.f, pi/2.f } )
		{
			float const near = 0.3f;
			float const far = 300.f;
			Mat44f const p = make_perspective_projection(fov, aspect, near, far);
			expect_vector( project(p, Vec4f{0.f, 0.f, -near, 1.f}),
				Vec4f{0.f, 0.f, -1.f, 1.f}, "near plane" );
			expect_vector( project(p, Vec4f{0.f, 0.f, -far, 1.f}),
				Vec4f{0.f, 0.f, 1.f, 1.f}, "far plane" );
			float const halfHeight = near * std::tan(fov/2.f);
			expect_near( project(p, Vec4f{0.f, halfHeight, -near, 1.f}).y, 1.f, "top edge" );
			expect_near( project(p, Vec4f{0.f, -halfHeight, -near, 1.f}).y, -1.f, "bottom edge" );
			expect_near( project(p, Vec4f{halfHeight*aspect, 0.f, -near, 1.f}).x, 1.f, "right edge" );
			expect_near( project(p, Vec4f{-halfHeight*aspect, 0.f, -near, 1.f}).x, -1.f, "left edge" );
			float const middleZ = project(p, Vec4f{0.f, 0.f, -10.f, 1.f}).z;
			if( !(middleZ > -1.f && middleZ < 1.f) )
				throw std::runtime_error( "Interior point must remain inside the depth range" );
		}
	std::cout << "PASS 6/8: perspective clipping, vertical FOV and aspect ratio\n";

	Mat44f const distinct{ {
		1.f, 2.f, 3.f, 4.f,
		5.f, 6.f, 7.f, 8.f,
		9.f, 10.f, 11.f, 12.f,
		13.f, 14.f, 15.f, 16.f
	} };
	Mat33f const extracted = mat44_to_mat33(distinct);
	float const expected[9]{1.f, 2.f, 3.f, 5.f, 6.f, 7.f, 9.f, 10.f, 11.f};
	for( std::size_t i = 0; i < 9; ++i )
		expect_near( extracted.v[i], expected[i], "top-left 3x3 without transposition" );
	std::cout << "PASS 7/8: 4x4 to 3x3 extraction\n";

	expect_near( dot(Vec3f{1.f, 2.f, 3.f}, Vec3f{4.f, -1.f, 2.f}), 8.f, "imported dot product" );
	Vec3f const normal = cross(Vec3f{1.f, 0.f, 0.f}, Vec3f{0.f, 1.f, 0.f});
	expect_near( normal.x, 0.f, "cross x" );
	expect_near( normal.y, 0.f, "cross y" );
	expect_near( normal.z, 1.f, "cross z" );
	expect_near( length(normalize(Vec3f{2.f, -3.f, 6.f})), 1.f, "imported normalization" );
	std::cout << "PASS 8/8: imported vector operations\nALL 1.1 CHECKS PASSED\n";
	return EXIT_SUCCESS;
}
catch( std::exception const& error )
{
	std::cerr << "FAIL: " << error.what() << '\n';
	return EXIT_FAILURE;
}
