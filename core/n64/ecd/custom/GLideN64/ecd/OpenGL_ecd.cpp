#include "GLideN64_ecd.h"
#include <stdio.h>
#include <plugin/plugin.h>

#include "../GLideN64.h"
#include "../OpenGL.h"
#include "../gDP.h"
#include "../Config.h"
#include "../Log.h"

#include <libretro_private.h>

class OGLVideoEcd : public OGLVideo
{
public:
	OGLVideoEcd() {}

private:
	void _setAttributes();
	void _getDisplaySize();

	virtual bool _start();
	virtual void _stop();
	virtual void _swapBuffers();
	virtual void _saveScreenshot();
	virtual bool _resizeWindow();
	virtual void _changeWindow();
};

OGLVideo & OGLVideo::get()
{
	static OGLVideoEcd video;
	return video;
}

bool OGLVideoEcd::_start()
{
	m_bFullscreen = 1;
	m_screenWidth = get_retro_screen_width();
	m_screenHeight = get_retro_screen_height();
	_setBufferSize();

	LOG(LOG_VERBOSE, "[gles2GlideN64]: Create setting videomode %dx%d\n", m_screenWidth, m_screenHeight);

	return true;
}

void OGLVideoEcd::_stop()
{
}

void OGLVideoEcd::_swapBuffers()
{
	libretro_swap_buffer = true;
}

void OGLVideoEcd::_saveScreenshot()
{
}

bool OGLVideoEcd::_resizeWindow()
{
	m_bFullscreen = false;
	m_width = m_screenWidth = m_resizeWidth;
	m_height = m_screenHeight = m_resizeHeight;

	_setBufferSize();
	isGLError(); // reset GL error.
	return true;
}

void OGLVideoEcd::_changeWindow()
{
}
