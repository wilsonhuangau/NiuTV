#!/usr/bin/env python3
"""Fake fnOS 飞牛影视 server for testing NiuTV (stdlib only).

It implements the parts of the API the client uses and VERIFIES requests exactly like the real
server does (algorithm from FnApi.kt):

  Authx: nonce=<6 digits>&timestamp=<ms>&sign=md5(API_KEY_path_nonce_ts_md5(signData)_API_SECRET)
  signData = GET with query -> keys sorted ascending, "k=v" joined by "&" (values decoded)
             otherwise      -> the raw request body (POST bodies must end with "nonce":"<6 digits>")

Wrong signature -> {"code":5000}; unknown / expired token -> {"code":-2}.
Images (/sys/img) and media (/media/range) only need the token (Authorization header + Trim-MC-token cookie).

Control endpoints (no auth): /__records /__expire /__reset /__config?v2=0|1 /__flaky?n=1
"""
import argparse
import hashlib
import json
import os
import re
import sys
import threading
import time
import uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qsl, unquote, urlsplit

API_KEY = "NDzZTVxnRKP8Z0jXg1VAMonaG8akvh"
API_SECRET = "16CCEB3D-AB42-077D-36A1-F355324E4237"
USER, PASSWORD = "test", "test123"
DURATION = 60  # seconds, same as the generated test video

HERE = os.path.dirname(os.path.abspath(__file__))


def md5(s):
    if isinstance(s, str):
        s = s.encode("utf-8")
    return hashlib.md5(s).hexdigest()


def sha256(s):
    return hashlib.sha256(s.encode("utf-8")).hexdigest()


def gid(*parts):
    return md5("niutv-mock:" + ":".join(str(p) for p in parts))


# ---------------------------------------------------------------- fake library
MOVIE_TITLES = [
    "星河漫游者", "长夜将尽", "九尾之山", "湖畔夏日", "沉默的海", "夜航船", "雾都来信", "最后的列车",
    "纸飞机", "白色季风", "霓虹猎人", "旧街角咖啡馆", "云端之上", "静默地带", "月光下的奔跑", "老城故事",
    "深海回响", "时光邮局", "追光者", "暮色四合", "远山的呼唤", "镜中人", "迷途羔羊", "西风渡",
    "无声证词", "银杏落时", "蓝色独白", "星尘大道", "海边的来信", "一千零一夜",
]
SERIES_TITLES = [
    "南城旧事", "长河落日", "群星纪元", "破浪", "有风的小镇", "庭院深深", "回环", "雪落无声",
    "烟火人间", "显微镜下", "江湖夜雨", "大理寺夜话",
]
GENRES = ["剧情", "喜剧", "科幻", "悬疑", "动作", "爱情"]
OVERVIEW = "这是一段用于测试的简介。主人公在一座陌生的城市里寻找失踪多年的朋友，一路上遇到了形形色色的人，也逐渐发现了埋藏在时间深处的秘密。"


class Library:
    def __init__(self, assets):
        self.assets = assets
        self.libs = [
            {"guid": gid("lib", "movie"), "title": "电影", "category": "Movie", "poster": self.img("lib", 0, "poster", 0)},
            {"guid": gid("lib", "tv"), "title": "电视剧", "category": "TV", "poster": self.img("lib", 1, "poster", 1)},
        ]
        self.items = {}   # guid -> dict (movies, series, seasons, episodes)
        self.order = []   # insertion order of top-level items
        self.media = {}   # media_guid -> item_guid
        mv, tv = self.libs[0]["guid"], self.libs[1]["guid"]
        for i, t in enumerate(MOVIE_TITLES):
            g = gid("movie", i)
            it = self._base(g, t, "Movie", i, mv, "电影", "Movie")
            it.update({"duration": DURATION, "single_child_guid": ""})
            self.items[g] = it
            self.order.append(g)
            self._media_for(g)
        for i, t in enumerate(SERIES_TITLES):
            g = gid("tv", i)
            it = self._base(g, t, "TV", i + 100, tv, "电视剧", "TV")
            seasons = []
            total = 0
            for s in (1, 2):
                sg = gid("season", i, s)
                n_eps = 8 + (i + s) % 5  # 8..12
                total += n_eps
                sit = self._base(sg, "第 %d 季" % s, "Season", i + 100 + s, tv, "电视剧", "TV")
                sit.update({"parent_guid": g, "season_number": s, "episode_number": n_eps,
                            "local_number_of_episodes": n_eps, "tv_title": t})
                self.items[sg] = sit
                seasons.append(sg)
                eps = []
                for e in range(1, n_eps + 1):
                    eg = gid("ep", i, s, e)
                    eit = self._base(eg, "第 %d 集 %s" % (e, "风起云涌" if e % 2 else "暗流涌动"), "Episode", i + s + e,
                                     tv, "电视剧", "TV")
                    eit.update({"parent_guid": sg, "parent_title": "第 %d 季" % s, "tv_title": t, "season_number": s,
                                "episode_number": e, "duration": DURATION, "poster": self.img(eg, e, "backdrop", e)})
                    self.items[eg] = eit
                    self._media_for(eg)
                    eps.append(eg)
                sit["_children"] = eps
            it.update({"local_number_of_seasons": 2, "local_number_of_episodes": total, "number_of_episodes": total,
                       "number_of_seasons": 2, "_children": seasons})
            self.items[g] = it
            self.order.append(g)

    def img(self, g, n, kind, k):
        if kind == "poster":
            name = "poster_%02d" % (k % 10 + 1)
        else:
            name = "backdrop_%d" % (k % 5 + 1)
        # every second image is served as webp (like the real server) when the webp copy exists
        ext = ".webp" if (n % 2 == 0 and os.path.exists(os.path.join(self.assets, name + ".webp"))) else ".jpg"
        name += ext
        h = md5(str(g))
        return "/%s/%s/%s" % (h[:2], h[2:4], name)

    def _base(self, g, title, typ, n, anc, anc_name, anc_cat):
        month = 1 + n % 12
        return {
            "guid": g, "lan": "zh-CN", "imdb_id": "tt%07d" % (1000 + n), "trim_id": "tt%d" % (200000 + n),
            "tv_title": "", "title": title, "type": typ,
            "poster": self.img(g, n, "poster", n), "poster_width": 600, "poster_height": 900,
            "still_path": self.img(g, n, "backdrop", n),
            "is_favorite": 0, "watched": 0, "watched_ts": 0, "vote_average": "%.1f" % (5 + (n * 7 % 40) / 10.0),
            "media_stream": {"resolutions": ["720"], "audio_type": None, "color_range_type": ["SDR"]},
            "release_date": "%d-%02d-%02d" % (2015 + n % 11, month, 1 + n % 28), "season_number": 0,
            "number_of_episodes": 0, "local_number_of_episodes": 0, "local_number_of_seasons": 0,
            "ancestor_guid": anc, "ancestor_name": anc_name, "ancestor_category": anc_cat,
            "single_child_guid": "", "file_name": "", "overview": OVERVIEW, "can_play": 1, "play_error": "",
            "parent_guid": anc, "duration": 0, "logic_type": 0,
            "genres": [{"id": 1 + n % 6, "name": GENRES[n % 6]}],
            "_n": n, "_created": 1700000000 + n * 3600,
        }

    def _media_for(self, item_guid):
        mg = gid("media", item_guid)
        self.media[mg] = item_guid
        return mg

    def media_of(self, item_guid):
        return gid("media", item_guid)

    def public(self, it, progress):
        o = {k: v for k, v in it.items() if not k.startswith("_")}
        p = progress.get(it["guid"])
        if p:
            o["watched_ts"] = p["ts"]
            o["watched"] = 1 if p["watched"] else 0
        return o

    def first_episode(self, guid):
        it = self.items.get(guid)
        while it and it["type"] in ("TV", "Season"):
            ch = it.get("_children") or []
            if not ch:
                return None
            it = self.items[ch[0]]
        return it


# ---------------------------------------------------------------- server state
class State:
    def __init__(self, assets):
        self.lock = threading.RLock()
        self.assets = assets
        self.lib = Library(assets)
        self.tokens = set()
        self.reset()
        self.v2_enabled = True
        self.flaky = 0
        self.video = os.path.join(assets, "test.mp4")

    def reset(self):
        with self.lock:
            self.records = []     # play/record bodies
            self.watched = []     # item/watched guids
            self.range_log = []   # media/range requests
            self.logins = []      # {"api": "v2"|"v1", "ok": bool}
            self.calls = {}       # path -> count (authenticated API calls that succeeded)
            self.bad_sign = 0
            self.expired_hits = 0
            self.expire_count = 0
            self.img_hits = 0
            self.plays = []       # play/play bodies (transcode requests)
            self.hls_hits = []
            self.sub_hits = 0
            self.cookie_echo = 0
            self.progress = {}    # item_guid -> {ts, duration, watched, updated}


def make_state(assets):
    return State(assets)


# ---------------------------------------------------------------- handler
class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "NiuTVMock/1.0"
    state = None
    verbose = False

    def log_message(self, fmt, *args):
        if self.verbose:
            sys.stderr.write("[mock] %s\n" % (fmt % args))

    # -- plumbing
    def _send(self, status, body=b"", ctype="application/json; charset=utf-8", headers=None):
        if isinstance(body, (dict, list)):
            body = json.dumps(body, ensure_ascii=False).encode("utf-8")
        elif isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def _api(self, code, data=None, msg=""):
        self._send(200, {"code": code, "msg": msg, "data": data})

    def _body(self):
        n = int(self.headers.get("Content-Length") or 0)
        return self.rfile.read(n) if n else b""

    def do_GET(self):
        self._dispatch("GET")

    def do_POST(self):
        self._dispatch("POST")

    do_PUT = do_PATCH = do_DELETE = do_POST

    def do_HEAD(self):
        self._dispatch("HEAD")

    # -- auth
    def _verify_sign(self, path, raw_body, query):
        """Returns None if OK else an error string."""
        authx = self.headers.get("Authx")
        if not authx:
            return "missing Authx"
        parts = dict(p.split("=", 1) for p in authx.split("&") if "=" in p)
        nonce, ts, sign = parts.get("nonce", ""), parts.get("timestamp", ""), parts.get("sign", "")
        if not re.fullmatch(r"\d{6}", nonce):
            return "bad nonce"
        if not ts.isdigit() or abs(int(ts) - time.time() * 1000) > 5 * 60 * 1000:
            return "bad timestamp"
        if query:
            sign_data = "&".join("%s=%s" % (k, v) for k, v in sorted(query, key=lambda kv: kv[0]))
        else:
            sign_data = raw_body.decode("utf-8", "replace")
            if self.command in ("POST", "PUT", "PATCH") and not re.search(r'"nonce":"\d{6}"\}$', sign_data):
                return "body must end with nonce"
        expect = md5("%s_%s_%s_%s_%s_%s" % (API_KEY, path, nonce, ts, md5(sign_data), API_SECRET))
        if expect != sign:
            return "signature mismatch (path=%s signData=%r)" % (path, sign_data)
        return None

    def _token_ok(self):
        auth = self.headers.get("Authorization", "")
        ck = self.headers.get("Cookie", "")
        m = re.search(r"(?:^|;\s*)Trim-MC-token=([^;]+)", ck)
        cookie_tok = m.group(1) if m else ""
        st = self.state
        with st.lock:
            return bool(auth) and auth == cookie_tok and auth in st.tokens

    def _dispatch(self, method):
        try:
            self._handle(method)
        except (BrokenPipeError, ConnectionResetError):
            pass
        except Exception as e:  # noqa
            import traceback
            traceback.print_exc()
            try:
                self._send(500, {"code": -500, "msg": "mock error: %r" % e})
            except Exception:
                pass

    def _handle(self, method):
        st = self.state
        u = urlsplit(self.path)
        path = u.path
        query = parse_qsl(u.query, keep_blank_values=True)
        raw = self._body() if method not in ("GET", "HEAD") else b""

        if path == "/":
            return self._send(200, "<html><body>fnOS web ui</body></html>", "text/html; charset=utf-8")
        if path.startswith("/__"):
            return self._control(path, dict(query))

        if not (path.startswith("/v/api/") or path.startswith("/v/media/")):
            return self._send(404, "not found", "text/plain")

        # Images and media: token only (like FnTvbox / mpv send), no Authx.
        if path.startswith("/v/api/v1/sys/img/"):
            return self._image(path)
        if path.startswith("/v/api/v1/media/range/"):
            return self._range(path, method)
        if path.startswith("/v/media/"):
            return self._hls(path)
        if path.startswith("/v/api/v1/subtitle/dl/"):
            return self._subtitle()

        # Everything else is signed.
        err = self._verify_sign(path, raw, query)
        with st.lock:
            if err is None and st.flaky > 0:
                st.flaky -= 1
                err = "injected flaky failure"
            if err is not None:
                st.bad_sign += 1
        if err is not None:
            return self._api(5000, None, "invalid sign: " + err)

        body = {}
        if raw:
            try:
                body = json.loads(raw.decode("utf-8"))
            except Exception:
                return self._api(-1, None, "bad json")

        # unauthenticated endpoints (sign only)
        if path == "/v/api/v2/user/loginByPassword":
            return self._login(body, v2=True)
        if path == "/v/api/v1/login":
            return self._login(body, v2=False)
        if path in ("/v/api/v1/sys/config", "/v/api/v1/sys/version", "/v/api/v1/server/info"):
            return self._sys(path)

        if not self._token_ok():
            with st.lock:
                st.expired_hits += 1
            return self._api(-2, None, "Auth Expired")

        with st.lock:
            st.calls[path] = st.calls.get(path, 0) + 1
            if "gw=mock" in self.headers.get("Cookie", ""):
                st.cookie_echo += 1
        return self._route(method, path, query, body)

    # -- control
    def _control(self, path, q):
        st = self.state
        if path == "/__records":
            with st.lock:
                return self._send(200, {
                    "records": st.records, "watched": st.watched, "range": st.range_log, "logins": st.logins,
                    "calls": st.calls, "bad_sign": st.bad_sign, "expired_hits": st.expired_hits,
                    "expire_count": st.expire_count, "img_hits": st.img_hits, "plays": st.plays,
                    "hls_hits": st.hls_hits, "sub_hits": st.sub_hits, "cookie_echo": st.cookie_echo,
                    "progress": st.progress,
                })
        if path == "/__expire":
            with st.lock:
                st.tokens.clear()
                st.expire_count += 1
            return self._send(200, {"ok": True})
        if path == "/__reset":
            st.reset()
            return self._send(200, {"ok": True})
        if path == "/__config":
            with st.lock:
                if "v2" in q:
                    st.v2_enabled = q["v2"] not in ("0", "false")
            return self._send(200, {"ok": True, "v2": st.v2_enabled})
        if path == "/__flaky":
            with st.lock:
                st.flaky = int(q.get("n", "1"))
            return self._send(200, {"ok": True, "flaky": st.flaky})
        return self._send(404, {"error": "unknown control"})

    # -- login
    def _login(self, body, v2):
        st = self.state
        if v2 and not st.v2_enabled:
            return self._api(-1, None, "Not Implemented")
        ok = (body.get("username") == USER and
              body.get("password") == (sha256(PASSWORD) if v2 else PASSWORD) and
              body.get("app_name") == "trimemedia-web")
        with st.lock:
            st.logins.append({"api": "v2" if v2 else "v1", "ok": ok})
        if not ok:
            return self._api(2001, None, "用户名或密码错误")
        tok = uuid.uuid4().hex
        with st.lock:
            st.tokens.add(tok)
        self._send(200, {"code": 0, "msg": "", "data": {"token": tok}},
                   headers={"Set-Cookie": "gw=mock; Path=/; HttpOnly"})

    def _sys(self, path):
        if path.endswith("config"):
            return self._api(0, {"default_img": {}, "initialized": True, "server_name": "飞牛影视 Mock",
                                 "server_guid": gid("server"), "supported_languages": ["zh-CN", "en"],
                                 "default_language": "zh-CN"})
        if path.endswith("version"):
            return self._api(0, {"version": "0.9.7", "mediasrvVersion": "0.8.35"})
        return self._api(0, {"guid": gid("server"), "name": "飞牛影视 Mock", "lan": "zh-CN"})

    # -- routes
    def _route(self, method, path, query, body):
        st, lib = self.state, self.state.lib
        p = path[len("/v/api/v1/"):] if path.startswith("/v/api/v1/") else ""
        q = dict(query)

        if p == "user/info":
            return self._api(0, {"username": USER, "nickname": "测试用户", "guid": gid("user"), "is_admin": 1})
        if p == "mediadb/list":
            return self._api(0, [dict(l) for l in lib.libs])
        if p == "item/list" and method == "POST":
            return self._item_list(body)
        m = re.fullmatch(r"item/([0-9a-f]{32})", p)
        if m and method == "GET":
            it = lib.items.get(m.group(1))
            if not it:
                return self._api(-1, None, "item not found")
            with st.lock:
                return self._api(0, lib.public(it, st.progress))
        m = re.fullmatch(r"season/list/([0-9a-f]{32})", p)
        if m:
            it = lib.items.get(m.group(1))
            if not it or it["type"] != "TV":
                return self._api(0, [])
            with st.lock:
                return self._api(0, [lib.public(lib.items[g], st.progress) for g in it["_children"]])
        m = re.fullmatch(r"episode/list/([0-9a-f]{32})", p)
        if m:
            it = lib.items.get(m.group(1))
            if not it or it["type"] != "Season":
                return self._api(0, [])
            with st.lock:
                return self._api(0, [lib.public(lib.items[g], st.progress) for g in it["_children"]])
        if p == "play/list":
            with st.lock:
                rows = sorted((g for g, v in st.progress.items() if v["ts"] > 0 and not v["watched"]),
                              key=lambda g: -st.progress[g]["updated"])
                out = []
                for g in rows:
                    it = lib.items.get(g)
                    if not it:
                        continue
                    o = lib.public(it, st.progress)
                    pr = st.progress[g]
                    o.update({"ts": pr["ts"], "duration": pr["duration"] or DURATION, "media_guid": lib.media_of(g),
                              "video_guid": gid("video", g), "audio_guid": gid("audio", g, 0),
                              "subtitle_guid": gid("sub", g, 0)})
                    out.append(o)
                return self._api(0, out)
        if p == "search/list":
            kw = q.get("q", "")
            if not kw:
                return self._api(0, [])
            with st.lock:
                return self._api(0, [lib.public(lib.items[g], st.progress) for g in lib.order
                                     if kw in lib.items[g]["title"]])
        m = re.fullmatch(r"person/list/([0-9a-f]{32})", p)
        if m and method == "POST":
            names = [("张远", "Director"), ("林小夏", "Actor"), ("陈山", "Actor"), ("王一诺", "Actor"), ("赵岚", "Writer")]
            lst = [{"person_guid": gid("person", m.group(1), i), "job": j, "order": i + 1, "name": n,
                    "original_name": n, "biography": "", "known_for_department": "Acting",
                    "profile_path": lib.img(m.group(1), i, "poster", i + 3)} for i, (n, j) in enumerate(names)]
            return self._api(0, {"total": len(lst), "list": lst})
        if p == "play/info" and method == "POST":
            return self._play_info(body)
        if p == "stream" and method == "POST":
            return self._stream(body)
        if p == "play/play" and method == "POST":
            return self._play_play(body)
        if p == "play/quality" and method == "POST":
            return self._api(0, {"qualities": self._qualities()})
        m = re.fullmatch(r"stream/list/([0-9a-f]{32})", p)
        if m:
            g = m.group(1)
            return self._api(0, {"files": [{"guid": lib.media_of(g)}], "video_streams": [{"guid": gid("video", g)}],
                                 "audio_streams": [{"guid": gid("audio", g, i), "language": l, "index": i}
                                                   for i, l in enumerate(("chi", "eng"))],
                                 "subtitle_streams": [{"guid": gid("sub", g, 0), "language": "chi",
                                                       "codec_name": "mov_text", "index": 0}]})
        if p == "play/record" and method == "POST":
            return self._play_record(body)
        if p == "item/watched" and method == "POST":
            g = body.get("item_guid", "")
            if g not in lib.items:
                return self._api(-1, None, "item not found")
            with st.lock:
                st.watched.append(g)
                pr = st.progress.setdefault(g, {"ts": 0, "duration": DURATION, "watched": False, "updated": time.time()})
                pr["watched"] = True
            return self._api(0, True)
        return self._api(-1, None, "Not Implemented: " + path)

    def _play_play(self, body):
        st, lib = self.state, self.state.lib
        need = ["media_guid", "video_guid", "video_encoder", "resolution", "bitrate", "startTimestamp",
                "audio_encoder", "audio_guid", "subtitle_guid", "channels", "forced_sdr"]
        miss = [k for k in need if k not in body]
        if miss:
            return self._api(-1, None, "missing fields: %s" % miss)
        item = lib.media.get(body["media_guid"])
        if not item:
            return self._api(-1, None, "media not found")
        if body["video_guid"] != gid("video", item) or body["video_encoder"] not in ("h264", "hevc"):
            return self._api(8192, None, "ParameterError")
        with st.lock:
            rec = dict(body)
            rec.pop("nonce", None)
            st.plays.append(rec)
        return self._api(0, {"play_link": "/v/media/%s/preset.m3u8" % md5(body["media_guid"] + body["resolution"])})

    def _qualities(self):
        return [{"bitrate": 5000000, "resolution": "1080", "progressive": True, "is_m3u8": False},
                {"bitrate": 3000000, "resolution": "720", "progressive": True, "is_m3u8": False},
                {"bitrate": 1500000, "resolution": "480", "progressive": True, "is_m3u8": False}]

    def _item_list(self, body):
        st, lib = self.state, self.state.lib
        anc, par = body.get("ancestor_guid"), body.get("parent_guid")
        types = ((body.get("tags") or {}).get("type")) or None
        if par:
            it = lib.items.get(par)
            rows = [lib.items[g] for g in (it.get("_children") or [])] if it else []
        else:
            rows = [lib.items[g] for g in lib.order if not anc or lib.items[g]["ancestor_guid"] == anc]
        if types:
            rows = [r for r in rows if r["type"] in types]
        col = body.get("sort_column", "create_time")
        key = {"create_time": lambda r: r["_created"], "sort_title": lambda r: r["title"],
               "vote_average": lambda r: float(r["vote_average"]), "release_date": lambda r: r["release_date"]}.get(
            col, lambda r: r["_created"])
        rows = sorted(rows, key=key, reverse=(body.get("sort_type", "DESC") == "DESC"))
        page, size = max(1, int(body.get("page", 1))), max(1, int(body.get("page_size", 20)))
        sl = rows[(page - 1) * size: page * size]
        with st.lock:
            lst = [lib.public(r, st.progress) for r in sl]
        return self._api(0, {"mdb_name": "", "mdb_category": "", "top_dir": "", "dir": "", "total": len(rows),
                             "list": lst})

    def _play_info(self, body):
        st, lib = self.state, self.state.lib
        g = body.get("item_guid", "")
        it = lib.items.get(g)
        if not it:
            return self._api(-1, None, "item not found")
        if it["type"] in ("TV", "Season"):
            it = lib.first_episode(g)
        g = it["guid"]
        with st.lock:
            pub = lib.public(it, st.progress)
            ts = st.progress.get(g, {}).get("ts", 0)
        pub.update({"posters": it["poster"], "is_watched": pub["watched"], "air_date": it["release_date"],
                    "number_of_seasons": it.get("local_number_of_seasons", 0)})
        return self._api(0, {"guid": g, "parent_guid": it["parent_guid"], "grand_guid": "",
                             "media_guid": lib.media_of(g), "video_guid": gid("video", g),
                             "audio_guid": gid("audio", g, 0), "subtitle_guid": gid("sub", g, 0), "ts": ts,
                             "type": it["type"], "play_config": {"skip_opening": None, "skip_ending": None},
                             "item": pub})

    def _stream(self, body):
        lib = self.state.lib
        mg = body.get("media_guid", "")
        if mg not in lib.media:
            return self._api(-1, None, "media not found")
        # The client must send ip=md5(account name) and a User-Agent header list (like the web client).
        if body.get("ip") != md5(USER):
            return self._api(-1, None, "bad ip field")
        if not isinstance((body.get("header") or {}).get("User-Agent"), list):
            return self._api(-1, None, "bad header field")
        size = os.path.getsize(self.state.video) if os.path.exists(self.state.video) else 0
        return self._api(0, {
            "file_stream": {"guid": mg, "path": "/vol1/1000/video/test.mp4", "file_name": "test.mp4", "size": size,
                            "type": 1, "can_play": 1, "play_error": ""},
            "video_stream": {"guid": gid("video", lib.media[mg]), "media_guid": mg, "codec_name": "h264", "width": 1280,
                             "height": 720, "resolution_type": "720", "bps": 800000, "color_range_type": "SDR",
                             "profile": "High"},
            "audio_streams": [
                {"guid": gid("audio", lib.media[mg], 0), "title": "", "language": "chi", "codec_name": "aac",
                 "channels": 2, "index": 0},
                {"guid": gid("audio", lib.media[mg], 1), "title": "", "language": "eng", "codec_name": "aac",
                 "channels": 2, "index": 1}],
            "subtitle_streams": [
                {"guid": gid("sub", lib.media[mg], 0), "title": "", "language": "chi", "codec_name": "mov_text",
                 "index": 0, "is_external": 0},
                {"guid": gid("sub", lib.media[mg], 1), "title": "外挂字幕", "language": "eng", "codec_name": "srt",
                 "index": 1, "is_external": 1}],
            "qualities": self._qualities(),
            "cloud_storage_info": {"valid": False, "disabled": False, "cloud_storage_type": 0},
            "header": {"User-Agent": ["Mozilla/5.0"]},
            "direct_link_qualities": [],
        })

    def _play_record(self, body):
        st, lib = self.state, self.state.lib
        need = ["item_guid", "media_guid", "video_guid", "audio_guid", "subtitle_guid", "ts", "duration"]
        miss = [k for k in need if k not in body]
        if miss:
            return self._api(-1, None, "missing fields: %s" % miss)
        g = body["item_guid"]
        if g not in lib.items or lib.media_of(g) != body["media_guid"]:
            return self._api(-1, None, "item/media mismatch")
        if not isinstance(body["ts"], int) or not isinstance(body["duration"], int) or body["ts"] <= 0:
            return self._api(-1, None, "bad ts/duration")
        with st.lock:
            rec = dict(body)
            rec.pop("nonce", None)
            rec["_time"] = time.time()
            st.records.append(rec)
            pr = st.progress.setdefault(g, {"ts": 0, "duration": body["duration"], "watched": False, "updated": 0})
            pr.update({"ts": body["ts"], "duration": body["duration"], "updated": time.time()})
            if body["duration"] > 0 and body["ts"] >= body["duration"] - 30:
                pr["watched"] = True
        return self._api(0, True)

    # -- binary endpoints
    def _image(self, path):
        st = self.state
        if not self._token_ok():
            return self._send(401, {"code": -2, "msg": "Auth Expired"})
        name = os.path.basename(unquote(path))
        f = os.path.join(st.assets, name)
        if not re.fullmatch(r"[A-Za-z0-9_.-]+", name) or not os.path.isfile(f):
            return self._send(404, "no image", "text/plain")
        with st.lock:
            st.img_hits += 1
        with open(f, "rb") as fh:
            data = fh.read()
        self._send(200, data, "image/webp" if name.endswith(".webp") else "image/jpeg", {"Cache-Control": "max-age=3600"})

    def _hls(self, path):
        st = self.state
        if not self._token_ok():
            return self._send(401, {"code": -2, "msg": "Auth Expired"})
        m = re.fullmatch(r"/v/media/([0-9a-f]{32})/([A-Za-z0-9_.-]+)", path)
        f = os.path.join(st.assets, "hls", m.group(2)) if m else ""
        if not m or not os.path.isfile(f):
            return self._send(404, "no hls", "text/plain")
        with st.lock:
            st.hls_hits.append(m.group(2))
        with open(f, "rb") as fh:
            data = fh.read()
        self._send(200, data, "application/vnd.apple.mpegurl" if f.endswith(".m3u8") else "video/mp2t")

    def _subtitle(self):
        if not self._token_ok():
            return self._send(401, {"code": -2, "msg": "Auth Expired"})
        srt = "1\n00:00:02,000 --> 00:00:08,000\n外挂字幕测试\n\n2\n00:00:20,000 --> 00:00:26,000\nExternal subtitle\n"
        with self.state.lock:
            self.state.sub_hits += 1
        self._send(200, srt, "application/x-subrip; charset=utf-8")

    def _range(self, path, method):
        st = self.state
        if not self._token_ok():
            return self._send(401, {"code": -2, "msg": "Auth Expired"})
        mg = path.rsplit("/", 1)[-1]
        if mg not in st.lib.media:
            return self._send(404, "no media", "text/plain")
        if not os.path.isfile(st.video):
            return self._send(500, "test.mp4 missing: run make_assets.sh", "text/plain")
        size = os.path.getsize(st.video)
        rng = self.headers.get("Range")
        start, end, status = 0, size - 1, 200
        if rng:
            m = re.fullmatch(r"bytes=(\d*)-(\d*)", rng.strip())
            if not m or (m.group(1) == "" and m.group(2) == ""):
                return self._send(416, "", "text/plain", {"Content-Range": "bytes */%d" % size})
            if m.group(1) == "":
                start, end = max(0, size - int(m.group(2))), size - 1
            else:
                start = int(m.group(1))
                end = min(int(m.group(2)), size - 1) if m.group(2) else size - 1
            if start >= size or start > end:
                return self._send(416, "", "text/plain", {"Content-Range": "bytes */%d" % size})
            status = 206
        length = end - start + 1
        with st.lock:
            st.range_log.append({"media_guid": mg, "range": rng, "status": status, "length": length})
        self.send_response(status)
        self.send_header("Content-Type", "video/mp4")
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(length))
        if status == 206:
            self.send_header("Content-Range", "bytes %d-%d/%d" % (start, end, size))
        self.end_headers()
        if method == "HEAD":
            return
        with open(st.video, "rb") as fh:
            fh.seek(start)
            left = length
            while left > 0:
                chunk = fh.read(min(65536, left))
                if not chunk:
                    break
                self.wfile.write(chunk)
                left -= len(chunk)


class Server(ThreadingHTTPServer):
    request_queue_size = 128
    daemon_threads = True


def build_server(host, port, assets, verbose=False):
    st = make_state(assets)
    handler = type("BoundHandler", (Handler,), {"state": st, "verbose": verbose})
    srv = Server((host, port), handler)
    srv.mock_state = st
    return srv


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=5666)
    ap.add_argument("--assets", default=os.path.join(HERE, "assets"))
    ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args()
    if not os.path.isfile(os.path.join(a.assets, "test.mp4")):
        sys.stderr.write("assets missing: run tools/mock_server/make_assets.sh first\n")
        sys.exit(2)
    srv = build_server(a.host, a.port, a.assets, a.verbose)
    print("mock fnOS on http://%s:%d  account %s / %s" % (a.host, a.port, USER, PASSWORD), flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
