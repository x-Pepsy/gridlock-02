// Windows side of GRIDLOCK '02: the game's window. The counterpart of the Cocoa part of gridlock.cpp, which includes this at its very end.
static double now() { return plat::now(); }

struct Window {
  Held held;
  Pacer pace;
  bool quit = false, ready = false, fresh = true, grabbed = false, busy = false, menus = true;
  int pw = 1, ph = 1;
  float scale = 1;
  double hidden = 0, touched = 0;  // fresh: the picture's place on the screen has changed; busy: a picture is being made
  void grab(bool on) {
    if (on == grabbed) return;
    grabbed = on;
    plat::grab(on);
  }
  bool inside(float x, float y, float edge) const { return x >= edge && y >= 0 && x < pw - edge && y < ph - edge; }
  // The player has gone elsewhere: nothing stays pressed, the pointer is free and the street waits.
  void away() {
    held.none(game.in);
    front.press = false;
    grab(false);
    if (ready && game.mode == Game::PLAY) {
      game.mode = Game::PAUSE;
      front.openPause();
    }
  }
  // Alt F4 in the middle of the game is asked for twice. The mouse and a logout are taken at their word.
  bool sure(bool keyboard) {
    if (!ready || !keyboard || (game.mode != Game::PLAY && game.mode != Game::REPLAY)) return true;
    if (game.mode == Game::REPLAY) game.endReplay();
    away();
    front.sel = (int)front.items().size() - 1;
    front.asked = true;
    return false;
  }
  void leave() {
    static bool done = false;
    if (done) return;
    done = true;
    saves.quit();
    grab(false);
    plat::hide();
    snd.stop();
    W.shut();
  }  // may come from the end of main or from a logout

  void open() {
    if (!plat::open("Gridlock '02", [](void *w, const plat::Event &e) { ((Window *)w)->event(e); }, this)) {
      plat::alert("OpenGL 4.1 is not available on this PC. A newer driver for the graphics card may help.");
      exit(1);
    }
    icon();
    labels();
  }
  // Keys are taken by their place, so W A S D lie under the same fingers on every keyboard. What is printed on them differs: the system is asked, and the
  // keycaps on the screen say Z Q S D in Paris.
  static void labels() {
    static const uint8_t CODE[] = {0, 11, 8, 2, 14, 3, 5, 4, 34, 38, 40, 37, 46, 45, 31, 35, 12, 15, 1, 17, 32, 9, 13, 7, 16, 6};
    for (int i = 0; i < 26; i++) {
      const char c = plat::letter(CODE[i]);
      ink.label[i] = c ? c : (char)('A' + i);
    }
  }
  // The picture in the taskbar: a cab-yellow plate with the name on it.
  static std::vector<uint8_t> plate(int N) {
    std::vector<uint8_t> px((size_t)N * N * 4, 0);
    CGContextRef g = CGBitmapContextCreate(px.data(), N, N, 8, N * 4, CGColorSpaceCreateDeviceRGB(), kCGImageAlphaPremultipliedLast);
    CGContextScaleCTM(g, N / 412., N / 412.);
    CGContextTranslateCTM(g, -50, -50);
    Paint p{g, 512, 512};
    p.fill(0xfbb51c, 50, 50, 412, 412);
    for (int i = 0; i < 18; i++)
      for (int j = 0; j < 2; j++) p.fill((i + j) % 2 ? 0xf7f0de : 0x14131a, 50 + i * 23.f, 92 + j * 23.f, 23.5f, 23.5f);
    p.text("GRID", F_IMPACT, 196, 256, 366, 0x14131a, 344);
    p.text("LOCK", F_IMPACT, 196, 256, 218, 0x14131a, 344);
    p.disc(0xe5361f, 386, 122, 84, 76);
    p.text("'02", F_MARK, 134, 382, 124, 0xffffff, 136, 0, 0x14131a, 13, .12f);
    CGContextSetBlendMode(g, kCGBlendModeClear);  // round corners
    const float r = 80;
    for (int k = 0; k < 4; k++) {
      const float sx = k & 1 ? 1.f : -1.f, sy = k & 2 ? 1.f : -1.f, cx = 256 + sx * 206, cy = 256 + sy * 206;
      std::vector<vec2> q = {{cx + sx, cy + sy}};
      for (int i = 0; i <= 16; i++) {
        const float a = PI / 2 * i / 16;
        q.push_back({cx - sx * r * (1 - cosf(a)), cy - sy * r * (1 - sinf(a))});
      }
      p.poly(0, q);
    }
    CGContextRelease(g);
    return px;
  }
  void icon() { plat::icon(plate(128).data(), 128); }

  void event(const plat::Event &e) {
    using namespace plat;  // the EV_ names
    Input &in = game.in;
    if (e.type == EV_CLOSE) {
      if (e.code) {  // the session ends, and with it the program as soon as this returns
        leave();
        return;
      }
      if (sure(e.on)) quit = true;
      return;
    }
    if (e.type == EV_PLACE) {
      fresh = true;
      return;
    }
    if (e.type == EV_FULL) {
      plat::full(!plat::isFull());
      touched = ::now();
      return;
    }
    if (!ready) return;
    if (e.type == EV_AWAY) return away();
    if (e.type == EV_TICK) return picture();
    touched = ::now();
    switch (e.type) {
      case EV_KEY:
        held.set(e.code, e.on, in);
        return;
      case EV_SHIFT:
        held.set(SRC_SHIFT, e.on, in);
        return;
      case EV_CTRL:
        held.set(SRC_CTRL, e.on, in);
        return;
      case EV_TURN:
        if (grabbed) {
          in.mx += e.x;
          in.my += e.y;
        }
        return;
      default:
        break;
    }
    if (e.type == EV_LEFT && !e.on) held.set(SRC_LEFT, false, in);
    if (e.type == EV_RIGHT && !e.on) held.set(SRC_RIGHT, false, in);
    if (!plat::active()) return;
    if (game.mode == Game::TITLE || game.mode == Game::PAUSE) {  // the menus and the map follow the pointer
      if (e.type == EV_WHEEL) {
        front.wheel += e.y;
        return;
      }
      front.point(e.x / pw, e.y / ph);
      if (e.type == EV_LEFT) {
        if (e.on)
          front.press = inside(e.x, e.y, 0);
        else {
          front.click = front.press;
          front.press = false;
        }
      }
      return;
    }
    if (!e.on) return;
    if (e.type == EV_LEFT && !grabbed) {  // the first click only takes hold of the mouse
      if (game.mode == Game::PLAY && inside(e.x, e.y, 0)) grab(true);
    } else if (e.type == EV_LEFT)
      held.set(SRC_LEFT, true, in);
    if (e.type == EV_RIGHT && grabbed) held.set(SRC_RIGHT, true, in);
  }
  // Follows the size of the window and the screen's beat.
  void place() {
    int w = 0, h = 0;
    plat::size(w, h);
    if (w < 1 || h < 1) return;  // on its way to the taskbar
    if (!fresh && w == pw && h == ph) return;
    fresh = false;
    pw = w;
    ph = h;
    scale = std::min(1.f, 1700.f / pw);
    pace.screen(plat::hz());
    R.budget = (float)std::min(13.5, 1000 / pace.hz * (pace.hz > 90 ? 1.62 : .82));
  }
  void show() {
    double t = now();
    const double due = t + pace.wait(t);
    if (due > t) {
      glFlush();
      if (t = now(); t < due) plat::sleep(due - t);
      t = now();
    }
    plat::swap();
    pace.shown(t, now());
  }  // the graphics chip gets its work before the wait, so that the picture is finished when its turn comes
  void picture() {
    if (busy) return;
    busy = true;
    const double t0 = now();
    const float dt = pace.step(t0);
    place();
    game.frame(dt, 0, pw, ph, scale * R.scale);
    pace.cost(std::max((float)(now() - t0) * 1000, R.gpuMs));
    show();
    busy = false;
  }
  void loading(float k) {
    plat::pump();
    place();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    front.loading(k, 0, pw, ph);
    plat::swap();
    if (quit) {
      leave();
      exit(0);
    }
  }
  void run() {
    open();
    saves.open(Saves::folder());
    game.init([this](float k) { loading(k); });
    game.warm(0, pw, ph, scale, [this](float k) { loading(.95f + .05f * k); });
    game.in = Input();
    held.none(game.in);
    ready = true;
    picture();
    snd.start();
    while (!quit && !front.quit) {
      plat::pump();
      const bool m0 = menus;
      menus = game.mode == Game::TITLE || game.mode == Game::PAUSE;
      if (menus)
        grab(false);
      else if (m0) {  // back in the street the mouse looks around again
        front.press = false;
        float x, y;
        if (plat::active() && plat::pointer(x, y)) grab(true);
      }
      if (menus != m0) labels();
      const bool here = plat::active(), see = plat::seen();
      ears.away = !here || (hidden > 0 && now() - hidden > 1);
      if (!here) away();
      // in the background there is no sound, and a menu that nobody touches needs no sixty pictures a second
      R.dozing = !see || !here || (game.mode == Game::PAUSE && now() - touched > 15);
      if (see) {
        hidden = 0;
        if (R.dozing) plat::sleep(.04);
        picture();
      } else {
        if (hidden == 0) hidden = now();
        if (now() - hidden > 1) away();
        plat::sleep(.05);
      }
    }
    leave();
  }
};
static Window window;

int main() {
  window.run();
  return 0;
}
