# FFmpeg headers

The headers under `include/` are copied unchanged from FFmpeg n9.1 (libavcodec 63.24, libavutil
61.19), only the ones the encoder needs. FFmpeg is licensed under the GNU Lesser General Public
License, version 2.1 or later; each header carries that notice. The full text is at
<https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt> and the sources at <https://ffmpeg.org>.

FFmpeg itself is not linked or shipped by this crate: the libraries are loaded at runtime from the
system (Linux) or from next to the executable (Windows).
