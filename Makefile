CXX      := g++
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -DGL_SILENCE_DEPRECATION
DEBUG_FLAGS := -std=c++17 -g -O0 -Wall -Wextra -DGL_SILENCE_DEPRECATION -fsanitize=address
TARGET   := kiro-term
SRCDIR   := src
OBJDIR   := build/obj

# ── Library flags ────────────────────────────────────────────
SDL2_CFLAGS  := $(shell pkg-config --cflags sdl2)
SDL2_LIBS    := $(shell pkg-config --libs   sdl2)
FT_CFLAGS    := $(shell pkg-config --cflags freetype2)
FT_LIBS      := $(shell pkg-config --libs   freetype2)
HB_CFLAGS    := $(shell pkg-config --cflags harfbuzz 2>/dev/null || echo "")
HB_LIBS      := $(shell pkg-config --libs   harfbuzz 2>/dev/null || echo "")

# macOS OpenGL framework
GL_LIBS      := -framework OpenGL

ALL_CFLAGS   := $(CXXFLAGS) -I$(SRCDIR) $(SDL2_CFLAGS) $(FT_CFLAGS) $(HB_CFLAGS)
ALL_LIBS     := $(SDL2_LIBS) $(FT_LIBS) $(HB_LIBS) $(GL_LIBS)

SRCS := $(wildcard $(SRCDIR)/*.cpp)
OBJS := $(patsubst $(SRCDIR)/%.cpp, $(OBJDIR)/%.o, $(SRCS))

.PHONY: all debug clean run

all: $(TARGET)

debug:
	$(MAKE) CXXFLAGS="$(DEBUG_FLAGS)" TARGET="$(TARGET)-debug"

$(TARGET): $(OBJS)
	$(CXX) $(ALL_CFLAGS) -o $@ $^ $(ALL_LIBS)
	@echo ""
	@echo "  ✓  Built: $(TARGET)"
	@echo "  Run:  ./$(TARGET)"
	@echo ""

$(OBJDIR)/%.o: $(SRCDIR)/%.cpp
	@mkdir -p $(OBJDIR)
	$(CXX) $(ALL_CFLAGS) -c $< -o $@

run: all
	./$(TARGET)

clean:
	rm -rf build $(TARGET)
