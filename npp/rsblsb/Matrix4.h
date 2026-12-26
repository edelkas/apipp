#pragma once

// rsblsb's 4x4 matrix: 16 floats as the shaders take them. The projection
// makers write OpenGL's glOrtho / glFrustum matrices column-major (the
// translation in m[12..14]); translate and makeView put theirs in m[3],
// m[7], m[11] (row-major places), as the binary does. RECON: parameter
// names.
namespace rsblsb {

struct Matrix4 {
	float m[16];

	// glOrtho(left, right, bottom, top, near, far). 0x04b06e90
	void makeOrthoProjection(float left, float right, float bottom, float top, float zNear, float zFar);
	// gluPerspective: the frustum of vertical field of view `fovY`
	// (radians) and width / height `aspect`. 0x04b06f60
	void makePerspectiveProjection(float fovY, float aspect, float zNear, float zFar);
	// glFrustum(left, right, bottom, top, near, far). 0x04b07070
	void makePerspectiveProjection(float left, float right, float bottom, float top, float zNear, float zFar);
	// gluLookAt from `eye` towards `target` with `up`; a zero-length
	// direction is used as it is. 0x04b07140
	void makeView(float eyeX, float eyeY, float eyeZ, float targetX, float targetY, float targetZ, float upX,
		float upY, float upZ);
	// Adds (x, y, z) to m[3], m[7], m[11]. 0x04b07460
	void translate(float x, float y, float z);
};

} // namespace rsblsb
