/* eSpeak NG build switches for the Him firmware and its PC test build.
 * Klatt is on (the tuned voice uses the Klatt voice source); everything that
 * needs an OS audio device, threads or another library is off. */
#define HAVE_MKSTEMP 0
#define USE_ASYNC 0
#define USE_KLATT 1
#define USE_LIBPCAUDIO 0
#define USE_LIBSONIC 0
#define USE_MBROLA 0
#define USE_SPEECHPLAYER 0
#define PACKAGE_VERSION "1.52.0"
