#include <stdio.h>
#include <jpeglib.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/v4l2-controls.h>
#include <linux/videodev2.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

enum BayerOrder { BAYER_RGGB, BAYER_GRBG, BAYER_GBRG, BAYER_BGGR };

struct LensInfo {
    const char *label;
    const char *subdev_name;
    const char *csiphy;
    const char *mbus_fmt;
    uint32_t pixfmt;
    BayerOrder bayer;
    int raw_w, raw_h;
    int rot_deg;
    bool mirror_x;
    int exp_min, exp_max, exp_init;
    int gain_min, gain_max, gain_init;
    int black8;
};

static LensInfo g_lenses[4] = {
    { "0.5× 超广角", "s5kjn1 2-0056",     "msm_csiphy2", "SGRBG10_1X10", V4L2_PIX_FMT_SGRBG10P, BAYER_GRBG, 4080, 3072, 270, false, 100, 6200, 3400,    2,   64,   32, 16 },
    { "1× 主摄",     "s5kgn5sp 3-003d",   "msm_csiphy3", "SGBRG10_1X10", V4L2_PIX_FMT_SGBRG10P, BAYER_GBRG, 4080, 3060,  90, false, 100, 5600, 2200, 1024, 8192, 2048, 16 },
    { "2× 长焦",     "s5kjn1 4-002d",     "msm_csiphy5", "SGRBG10_1X10", V4L2_PIX_FMT_SGRBG10P, BAYER_GRBG, 4080, 3072, 270, false, 100, 6200, 3400,    2,   64,   32, 16 },
    { "前摄",        "s5kgd2sp03 5-0010", "msm_csiphy4", "SRGGB10_1X10", V4L2_PIX_FMT_SRGGB10P, BAYER_GRBG, 3264, 2448,  90,  true, 100, 2800, 2200, 1024, 8192, 3584, 16 },
};

static std::atomic<bool> g_running{true};
static std::atomic<int>  g_want_lens{-1};
static std::atomic<int>  g_active_lens{-1};
static std::atomic<int64_t> g_last_req_ms{0};
static std::atomic<int>  g_ev_bias{0};
static std::atomic<bool> g_awb_on{true};
static std::atomic<bool> g_torch_on{false};

static std::mutex g_frame_mtx;
static std::condition_variable g_frame_cv;
static std::vector<uint8_t> g_latest_jpeg;
static std::atomic<uint64_t> g_frame_seq{0};

static int64_t now_ms()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

static std::string find_v4l_dev(const char *kind, const char *match)
{
    glob_t gl;
    std::string pat = std::string("/sys/class/video4linux/") + kind + "*/name";
    std::string out;
    if (glob(pat.c_str(), 0, nullptr, &gl) == 0) {
        for (size_t i = 0; i < gl.gl_pathc; i++) {
            std::ifstream f(gl.gl_pathv[i]);
            std::string nm;
            std::getline(f, nm);
            if (nm.find(match) != std::string::npos) {
                std::string p = gl.gl_pathv[i];
                p = p.substr(0, p.rfind('/'));
                out = "/dev/" + p.substr(p.rfind('/') + 1);
                break;
            }
        }
        globfree(&gl);
    }
    return out;
}

static void set_v4l2_ctrl(int fd, uint32_t id, int32_t val)
{
    if (fd < 0) return;
    struct v4l2_control c{};
    c.id = id;
    c.value = val;
    ioctl(fd, VIDIOC_S_CTRL, &c);
}

static void set_camss_pm(bool hold_on)
{
    int fd = open("/sys/bus/platform/devices/acb7000.isp/power/control", O_WRONLY);
    if (fd >= 0) {
        const char *v = hold_on ? "on\n" : "auto\n";
        (void)write(fd, v, strlen(v));
        close(fd);
    }
}

static void set_torch(bool on)
{
    int fd = open("/sys/class/leds/white:flash/brightness", O_WRONLY);
    if (fd >= 0) {
        const char *v = on ? "200\n" : "0\n";
        (void)write(fd, v, strlen(v));
        close(fd);
    }
    g_torch_on = on;
}

static void haptic_click()
{
    int fd = open("/sys/bus/i2c/devices/1-005a/rtp_play", O_WRONLY);
    if (fd >= 0) {
        (void)write(fd, "click\n", 6);
        close(fd);
    }
}

static std::vector<uint8_t> encode_jpeg_rgb(const uint8_t *rgb, int w, int h, int quality)
{
    struct jpeg_compress_struct cinfo{};
    struct jpeg_error_mgr jerr{};
    unsigned char *outbuf = nullptr;
    unsigned long outsize = 0;

    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);
    jpeg_mem_dest(&cinfo, &outbuf, &outsize);
    cinfo.image_width = w;
    cinfo.image_height = h;
    cinfo.input_components = 3;
    cinfo.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, quality, TRUE);
    jpeg_start_compress(&cinfo, TRUE);

    while (cinfo.next_scanline < cinfo.image_height) {
        JSAMPROW row = const_cast<JSAMPROW>(rgb + cinfo.next_scanline * w * 3);
        jpeg_write_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);

    std::vector<uint8_t> res;
    if (outbuf && outsize > 0) {
        res.assign(outbuf, outbuf + outsize);
        free(outbuf);
    }
    return res;
}

static inline uint8_t r10_8(const uint8_t *row, int x)
{
    return row[(x >> 2) * 5 + (x & 3)];
}

static void capture_worker()
{
    std::string vdev = find_v4l_dev("video", "msm_vfe0_video0");
    if (vdev.empty()) {
        fprintf(stderr, "ERROR: msm_vfe0_video0 not found\n");
        return;
    }
    fprintf(stderr, "Using capture node %s\n", vdev.c_str());

    while (g_running.load()) {
        int want = g_want_lens.load();
        if (want < 0) { set_camss_pm(false); usleep(50000); continue; }
        set_camss_pm(true);
        if (now_ms() - g_last_req_ms.load() > 5000) {
            g_want_lens = -1;
            set_torch(false);
            continue;
        }

        const LensInfo &L = g_lenses[want];
        std::string sd_path = find_v4l_dev("v4l-subdev", L.subdev_name);

        char cmd[512];
        snprintf(cmd, sizeof(cmd),
                 "media-ctl -d /dev/media0 -r >/dev/null 2>&1 && "
                 "media-ctl -d /dev/media0 -l '\"%s\":1->\"msm_csid0\":0[1],\"msm_csid0\":1->\"msm_vfe0_rdi0\":0[1]' >/dev/null 2>&1 && "
                 "media-ctl -d /dev/media0 -V '\"%s\":0[fmt:%s/%dx%d],\"%s\":0[fmt:%s/%dx%d],\"msm_csid0\":0[fmt:%s/%dx%d],\"msm_vfe0_rdi0\":0[fmt:%s/%dx%d]' >/dev/null 2>&1",
                 L.csiphy,
                 L.subdev_name, L.mbus_fmt, L.raw_w, L.raw_h,
                 L.csiphy,      L.mbus_fmt, L.raw_w, L.raw_h,
                 L.mbus_fmt, L.raw_w, L.raw_h,
                 L.mbus_fmt, L.raw_w, L.raw_h);
        if (system(cmd) != 0) {
            fprintf(stderr, "media-ctl setup failed for lens %d\n", want);
            usleep(300000);
            continue;
        }

        int vfd = open(vdev.c_str(), O_RDWR | O_NONBLOCK);
        if (vfd < 0) { perror("open vdev"); usleep(300000); continue; }
        int sfd = sd_path.empty() ? -1 : open(sd_path.c_str(), O_RDWR);

        struct v4l2_format fmt{};
        fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        fmt.fmt.pix_mp.width = L.raw_w;
        fmt.fmt.pix_mp.height = L.raw_h;
        fmt.fmt.pix_mp.pixelformat = L.pixfmt;
        fmt.fmt.pix_mp.num_planes = 1;
        if (ioctl(vfd, VIDIOC_S_FMT, &fmt) < 0) {
            perror("VIDIOC_S_FMT");
            close(vfd); if (sfd >= 0) close(sfd);
            usleep(300000);
            continue;
        }
        int stride = fmt.fmt.pix_mp.plane_fmt[0].bytesperline;
        if (stride <= 0) stride = (L.raw_w * 5) / 4;

        struct v4l2_requestbuffers req{};
        req.count = 4;
        req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        req.memory = V4L2_MEMORY_MMAP;
        if (ioctl(vfd, VIDIOC_REQBUFS, &req) < 0 || req.count == 0) {
            perror("VIDIOC_REQBUFS");
            close(vfd); if (sfd >= 0) close(sfd);
            usleep(300000);
            continue;
        }

        struct Buf { void *ptr = nullptr; size_t len = 0; };
        std::vector<Buf> bufs(req.count);
        for (uint32_t i = 0; i < req.count; i++) {
            struct v4l2_plane pl{};
            struct v4l2_buffer b{};
            b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            b.memory = V4L2_MEMORY_MMAP;
            b.index = i;
            b.m.planes = &pl;
            b.length = 1;
            if (ioctl(vfd, VIDIOC_QUERYBUF, &b) == 0) {
                bufs[i].len = pl.length;
                bufs[i].ptr = mmap(nullptr, pl.length, PROT_READ | PROT_WRITE, MAP_SHARED, vfd, pl.m.mem_offset);
                ioctl(vfd, VIDIOC_QBUF, &b);
            }
        }

        int cur_exp = L.exp_init;
        int cur_gain = L.gain_init;
        set_v4l2_ctrl(sfd, V4L2_CID_EXPOSURE, cur_exp);
        set_v4l2_ctrl(sfd, V4L2_CID_ANALOGUE_GAIN, cur_gain);

        enum v4l2_buf_type bt = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        if (ioctl(vfd, VIDIOC_STREAMON, &bt) < 0) {
            perror("VIDIOC_STREAMON");
            for (auto &bf : bufs) if (bf.ptr && bf.ptr != MAP_FAILED) munmap(bf.ptr, bf.len);
            close(vfd); if (sfd >= 0) close(sfd);
            usleep(350000);
            continue;
        }

        double awb_r = 1.0, awb_g = 1.0, awb_b = 1.0;
        uint64_t seq = 0;
        g_active_lens = want;
        {
            std::lock_guard<std::mutex> lk(g_frame_mtx);
            g_latest_jpeg.clear();
        }
        fprintf(stderr, "Streaming V4L2 lens %d (%s) %dx%d stride=%d\n", want, L.label, L.raw_w, L.raw_h, stride);

        int block_step = 2;
        int dw = (L.raw_w / 2) / block_step;
        int dh = (L.raw_h / 2) / block_step;
        std::vector<uint8_t> lin(dw * dh * 3);
        std::vector<uint8_t> rgb(dw * dh * 3);

        while (g_running.load() && g_want_lens.load() == want) {
            if (now_ms() - g_last_req_ms.load() > 5000) {
                fprintf(stderr, "Idle timeout: stopping lens %d\n", want);
                g_want_lens = -1;
                set_torch(false);
                break;
            }
            struct pollfd pfd{ vfd, POLLIN, 0 };
            int pr = poll(&pfd, 1, 250);
            if (pr <= 0) continue;

            struct v4l2_plane pl{};
            struct v4l2_buffer b{};
            b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            b.memory = V4L2_MEMORY_MMAP;
            b.m.planes = &pl;
            b.length = 1;
            if (ioctl(vfd, VIDIOC_DQBUF, &b) < 0) continue;

            const uint8_t *src = static_cast<const uint8_t *>(bufs[b.index].ptr);
            int rot = ((g_lenses[want].rot_deg % 360) + 360) % 360;
            int ow = (rot == 90 || rot == 270) ? dh : dw;
            int oh = (rot == 90 || rot == 270) ? dw : dh;
            int blk = L.black8;

            uint64_t sr = 0, sg = 0, sb = 0, cnt = 0, sluma = 0;
            for (int dy = 0; dy < dh; dy++) {
                const uint8_t *r0 = src + (dy * block_step * 2) * stride;
                const uint8_t *r1 = r0 + stride;
                for (int dx = 0; dx < dw; dx++) {
                    int sx = dx * block_step * 2;
                    uint8_t p00 = r10_8(r0, sx);
                    uint8_t p01 = r10_8(r0, sx + 1);
                    uint8_t p10 = r10_8(r1, sx);
                    uint8_t p11 = r10_8(r1, sx + 1);
                    int r = 0, g = 0, bl = 0;
                    switch (L.bayer) {
                        case BAYER_RGGB: r = p00; g = (p01 + p10) >> 1; bl = p11; break;
                        case BAYER_GRBG: r = p01; g = (p00 + p11) >> 1; bl = p10; break;
                        case BAYER_GBRG: r = p10; g = (p00 + p11) >> 1; bl = p01; break;
                        case BAYER_BGGR: r = p11; g = (p01 + p10) >> 1; bl = p00; break;
                    }
                    r  = std::max(0, r  - blk);
                    g  = std::max(0, g  - blk);
                    bl = std::max(0, bl - blk);
                    uint8_t *dp = &lin[(dy * dw + dx) * 3];
                    dp[0] = (uint8_t)r; dp[1] = (uint8_t)g; dp[2] = (uint8_t)bl;
                    if (((dx | dy) & 3) == 0) {
                        sluma += (r + g * 2 + bl) >> 2;
                        if (r > 6 && g > 6 && bl > 6 && r < 220 && g < 220 && bl < 220) {
                            sr += r; sg += g; sb += bl; cnt++;
                        }
                    }
                }
            }

            if (g_awb_on.load() && cnt > 32) {
                double mr = (double)sr / cnt, mg = (double)sg / cnt, mb = (double)sb / cnt;
                double tr = std::clamp(mg / std::max(4.0, mr), 0.80, 2.60);
                double tb = std::clamp(mg / std::max(4.0, mb), 0.80, 2.60);
                double a = (seq < 6) ? 0.55 : 0.12;
                awb_r = awb_r * (1.0 - a) + tr * a;
                awb_g = 1.0;
                awb_b = awb_b * (1.0 - a) + tb * a;
            } else if (!g_awb_on.load()) {
                awb_r = awb_g = awb_b = 1.0;
            }

            uint64_t nsamples = ((dw + 3) / 4) * ((dh + 3) / 4);
            double mean_lin = nsamples ? (double)sluma / nsamples : 40.0;
            double target_lin = 54.0 * std::pow(1.32, g_ev_bias.load());
            if (sfd >= 0 && (seq % 3 == 1)) {
                double ratio = target_lin / std::max(3.0, mean_lin);
                if (ratio > 1.18 || ratio < 0.84) {
                    double adj = std::clamp(ratio, 0.72, 1.38);
                    int ne = (int)std::round(cur_exp * adj);
                    if (ne > L.exp_max) {
                        double gr = (double)ne / L.exp_max;
                        cur_exp = L.exp_max;
                        cur_gain = std::clamp((int)std::round(cur_gain * gr), L.gain_min, L.gain_max);
                    } else if (ne < L.exp_min) {
                        cur_exp = L.exp_min;
                        cur_gain = std::clamp((int)std::round(cur_gain * adj), L.gain_min, L.gain_max);
                    } else {
                        cur_exp = ne;
                        if (cur_gain > L.gain_init && adj < 1.0)
                            cur_gain = std::clamp((int)std::round(cur_gain * adj), L.gain_min, L.gain_max);
                    }
                    set_v4l2_ctrl(sfd, V4L2_CID_EXPOSURE, cur_exp);
                    set_v4l2_ctrl(sfd, V4L2_CID_ANALOGUE_GAIN, cur_gain);
                }
            }

            uint8_t lut_r[256], lut_g[256], lut_b[256];
            double scale = 1.0 / std::max(120.0, 255.0 - blk);
            for (int i = 0; i < 256; i++) {
                double v = i * scale;
                lut_r[i] = (uint8_t)std::clamp(std::pow(std::clamp(v * awb_r, 0.0, 1.0), 1.0 / 2.2) * 255.0, 0.0, 255.0);
                lut_g[i] = (uint8_t)std::clamp(std::pow(std::clamp(v * awb_g, 0.0, 1.0), 1.0 / 2.2) * 255.0, 0.0, 255.0);
                lut_b[i] = (uint8_t)std::clamp(std::pow(std::clamp(v * awb_b, 0.0, 1.0), 1.0 / 2.2) * 255.0, 0.0, 255.0);
            }

            for (int dy = 0; dy < dh; dy++) {
                for (int dx = 0; dx < dw; dx++) {
                    const uint8_t *sp = &lin[(dy * dw + dx) * 3];
                    int mx = L.mirror_x ? (dw - 1 - dx) : dx;
                    int my = dy;
                    int ox, oy;
                    if (rot == 90)       { ox = dh - 1 - my; oy = mx; }
                    else if (rot == 180) { ox = dw - 1 - mx; oy = dh - 1 - my; }
                    else if (rot == 270) { ox = my;          oy = dw - 1 - mx; }
                    else                 { ox = mx;          oy = my; }
                    uint8_t *dp = &rgb[(oy * ow + ox) * 3];
                    dp[0] = lut_r[sp[0]]; dp[1] = lut_g[sp[1]]; dp[2] = lut_b[sp[2]];
                }
            }

            ioctl(vfd, VIDIOC_QBUF, &b);

            if (seq == 0 || seq == 12) {
                fprintf(stderr, "lens %d seq=%llu lin=%.1f exp=%d gain=%d awb=(%.2f,1.00,%.2f) out=%dx%d\n",
                        want, (unsigned long long)seq, mean_lin, cur_exp, cur_gain, awb_r, awb_b, ow, oh);
            }
            auto jpg = encode_jpeg_rgb(rgb.data(), ow, oh, 86);
            if (!jpg.empty()) {
                std::lock_guard<std::mutex> lk(g_frame_mtx);
                g_latest_jpeg = std::move(jpg);
                g_frame_seq++;
                g_frame_cv.notify_all();
            }
            seq++;
        }

        ioctl(vfd, VIDIOC_STREAMOFF, &bt);
        for (auto &bf : bufs) if (bf.ptr && bf.ptr != MAP_FAILED) munmap(bf.ptr, bf.len);
        close(vfd);
        if (sfd >= 0) close(sfd);
        g_active_lens = -1;
        { std::lock_guard<std::mutex> lk(g_frame_mtx); g_latest_jpeg.clear(); }
        if (g_want_lens.load() < 0) set_camss_pm(false);
        usleep(60000);
    }
}

static std::string get_param(const std::string &q, const std::string &k)
{
    std::string key = k + "=";
    size_t pos = q.find(key);
    if (pos == std::string::npos) return "";
    size_t end = q.find('&', pos);
    return q.substr(pos + key.size(), end == std::string::npos ? std::string::npos : end - pos - key.size());
}

static void send_resp(int fd, int code, const std::string &ctype, const void *body, size_t blen)
{
    std::ostringstream h;
    h << "HTTP/1.1 " << code << " OK\r\n"
      << "Content-Type: " << ctype << "\r\n"
      << "Content-Length: " << blen << "\r\n"
      << "Cache-Control: no-store\r\n"
      << "Connection: close\r\n\r\n";
    std::string hs = h.str();
    (void)send(fd, hs.data(), hs.size(), MSG_NOSIGNAL);
    if (blen > 0) (void)send(fd, body, blen, MSG_NOSIGNAL);
}

static void send_json(int fd, const std::string &j)
{
    send_resp(fd, 200, "application/json; charset=utf-8", j.data(), j.size());
}

static void handle_client(int cfd)
{
    char buf[2048];
    ssize_t n = recv(cfd, buf, sizeof(buf) - 1, 0);
    if (n <= 0) { close(cfd); return; }
    buf[n] = '\0';
    std::string req(buf);
    size_t sp1 = req.find(' '), sp2 = req.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos) { close(cfd); return; }
    std::string url = req.substr(sp1 + 1, sp2 - sp1 - 1);
    std::string path = url, query;
    size_t qpos = url.find('?');
    if (qpos != std::string::npos) { path = url.substr(0, qpos); query = url.substr(qpos + 1); }

    if (path == "/status") {
        int c = g_active_lens.load();
        std::ostringstream j;
        j << "{\"active\":" << (c >= 0 ? "true" : "false")
          << ",\"cam\":" << c
          << ",\"seq\":" << g_frame_seq.load()
          << ",\"torch\":" << (g_torch_on.load() ? "true" : "false")
          << ",\"awb\":" << (g_awb_on.load() ? "true" : "false")
          << ",\"ev\":" << g_ev_bias.load()
          << ",\"rot\":" << (c >= 0 ? g_lenses[c].rot_deg : 0)
          << "}";
        send_json(cfd, j.str());
    } else if (path == "/select") {
        g_last_req_ms = now_ms();
        std::string cs = get_param(query, "cam");
        int want = cs.empty() ? 1 : std::clamp(atoi(cs.c_str()), 0, 3);
        if (g_want_lens.load() != want) {
            std::lock_guard<std::mutex> lk(g_frame_mtx);
            g_latest_jpeg.clear();
        }
        g_want_lens = want;
        std::ostringstream j;
        j << "{\"ok\":true,\"cam\":" << want << ",\"rot\":" << g_lenses[want].rot_deg << "}";
        send_json(cfd, j.str());
    } else if (path == "/frame") {
        g_last_req_ms = now_ms();
        if (g_want_lens.load() < 0) g_want_lens = 1;
        std::vector<uint8_t> jpg;
        {
            std::unique_lock<std::mutex> lk(g_frame_mtx);
            int w = g_want_lens.load();
            if (g_latest_jpeg.empty() || g_active_lens.load() != w) {
                g_frame_cv.wait_for(lk, std::chrono::milliseconds(2500), [&] {
                    return !g_latest_jpeg.empty() && g_active_lens.load() == g_want_lens.load();
                });
            }
            jpg = g_latest_jpeg;
        }
        if (!jpg.empty()) send_resp(cfd, 200, "image/jpeg", jpg.data(), jpg.size());
        else send_json(cfd, "{\"ok\":false}");
    } else if (path == "/snap") {
        g_last_req_ms = now_ms();
        std::vector<uint8_t> jpg;
        {
            std::lock_guard<std::mutex> lk(g_frame_mtx);
            jpg = g_latest_jpeg;
        }
        if (jpg.empty()) {
            send_json(cfd, "{\"ok\":false,\"msg\":\"无画面\"}");
        } else {
            mkdir("/home/m2391/Pictures", 0755);
            chown("/home/m2391/Pictures", 1000, 1000);
            time_t t = time(nullptr);
            struct tm tm{};
            localtime_r(&t, &tm);
            char fn[256];
            snprintf(fn, sizeof(fn), "/home/m2391/Pictures/M2391_%04d%02d%02d_%02d%02d%02d.jpg",
                     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                     tm.tm_hour, tm.tm_min, tm.tm_sec);
            FILE *fp = fopen(fn, "wb");
            if (fp) {
                fwrite(jpg.data(), 1, jpg.size(), fp);
                fclose(fp);
                chown(fn, 1000, 1000);
                haptic_click();
                std::ostringstream j;
                j << "{\"ok\":true,\"path\":\"" << fn << "\",\"bytes\":" << jpg.size() << "}";
                send_json(cfd, j.str());
            } else {
                send_json(cfd, "{\"ok\":false,\"msg\":\"保存失败\"}");
            }
        }
    } else if (path == "/rotate") {
        int c = g_want_lens.load();
        if (c < 0) c = 1;
        g_lenses[c].rot_deg = (g_lenses[c].rot_deg + 90) % 360;
        std::ostringstream j;
        j << "{\"ok\":true,\"rot\":" << g_lenses[c].rot_deg << "}";
        send_json(cfd, j.str());
    } else if (path == "/torch") {
        std::string on = get_param(query, "on");
        set_torch(on == "1" || on == "true");
        send_json(cfd, std::string("{\"ok\":true,\"torch\":") + (g_torch_on.load() ? "true" : "false") + "}");
    } else if (path == "/awb") {
        std::string on = get_param(query, "on");
        g_awb_on = (on == "1" || on == "true");
        send_json(cfd, std::string("{\"ok\":true,\"awb\":") + (g_awb_on.load() ? "true" : "false") + "}");
    } else if (path == "/ev") {
        std::string v = get_param(query, "v");
        if (!v.empty()) g_ev_bias = std::clamp(atoi(v.c_str()), -3, 3);
        std::ostringstream j;
        j << "{\"ok\":true,\"ev\":" << g_ev_bias.load() << "}";
        send_json(cfd, j.str());
    } else if (path == "/stop") {
        g_want_lens = -1;
        set_torch(false);
        send_json(cfd, "{\"ok\":true}");
    } else {
        send_resp(cfd, 404, "text/plain", "not found", 9);
    }
    close(cfd);
}

static void sig_handler(int) { g_running = false; g_want_lens = -1; }

int main()
{
    signal(SIGTERM, sig_handler);
    signal(SIGINT, sig_handler);
    signal(SIGPIPE, SIG_IGN);

    std::thread worker(capture_worker);

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(18392);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(srv, (sockaddr *)&addr, sizeof(addr)) != 0 || listen(srv, 8) != 0) {
        perror("bind/listen 18392");
        return 1;
    }

    while (g_running) {
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(srv, &fds);
        timeval tv{0, 250000};
        if (select(srv + 1, &fds, nullptr, nullptr, &tv) > 0) {
            int cfd = accept(srv, nullptr, nullptr);
            if (cfd >= 0) std::thread(handle_client, cfd).detach();
        }
    }
    g_want_lens = -1;
    set_torch(false);
    set_camss_pm(false);
    close(srv);
    if (worker.joinable()) worker.join();
    return 0;
}
