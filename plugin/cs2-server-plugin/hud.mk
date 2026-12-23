# The Linux counterpart of hud.props: libserver.so with the HUD, and the Vulkan layer it draws through.
# Run by tools/build.sh inside the Steam Runtime "sniper" SDK: make -f hud.mk -j OUT=<folder>

include Makefile
.DEFAULT_GOAL := hud

OUT ?= ../../out/linux
OBJ = $(OUT)/obj

# As hud.props: no WebSocket client, the HUD's files and what it shares with the launcher.
HUD_SRC = hud_websocket_stub.cpp hud_overlay_linux.cpp $(filter-out hud_websocket_stub.cpp hud_overlay_linux.cpp,$(wildcard hud_*.cpp))
SHARED_SRC = ../../shared/gameinfo_session.cpp ../../shared/text.cpp ../../shared/posix_files.cpp
IMGUI_SRC = deps/imgui/imgui.cpp deps/imgui/imgui_draw.cpp deps/imgui/imgui_tables.cpp deps/imgui/imgui_widgets.cpp
UPSTREAM_SRC = $(patsubst ./%,%,$(filter-out websocket.cpp ./deps/easywsclient/easywsclient.cpp,$(SRC_FILES)))

# IMGUI_USE_WCHAR32 as the layer: both sides work on one ImGui context.
HUD_FLAGS = $(filter-out -shared,$(CXXFLAGS)) -DHUD_MINIMAL=1 -DIMGUI_USE_WCHAR32 -DNDEBUG -pthread \
	$(INCLUDE_DIRS) -I../../shared -isystem deps/imgui -Wa,-I../../fonts/saira-semi-condensed -MMD -MP
# The HUD's measurements are optimized as on Windows, without fusing or reordering float maths. Upstream's files stay
# as upstream builds them, unoptimized.
OPTIMIZE = -O2 -fno-strict-aliasing -ffp-contract=off

object = $(OBJ)/$(subst ../,up/,$(1:.cpp=.o))
$(OBJ)/%.cc.o: HUD_FLAGS += -w

HUD_OBJS = $(foreach s,$(HUD_SRC) $(SHARED_SRC),$(call object,$s))
IMGUI_OBJS = $(foreach s,$(IMGUI_SRC),$(call object,$s))
UPSTREAM_OBJS = $(foreach s,$(filter %.cpp,$(UPSTREAM_SRC)),$(call object,$s)) \
	$(foreach s,$(filter %.cc,$(UPSTREAM_SRC)),$(OBJ)/$s.o)

$(HUD_OBJS): EXTRA = $(OPTIMIZE) -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
# Hidden: this ImGui must not stand in for any other ImGui in the game's process.
$(IMGUI_OBJS): EXTRA = $(OPTIMIZE) -fvisibility=hidden

.PHONY: hud
hud: $(OUT)/libserver.so $(OUT)/libcsdm_vulkan_layer.so

define compile
$(call object,$1): $1
	@mkdir -p $$(@D)
	$(CXX) $$(HUD_FLAGS) $$(EXTRA) -c $$< -o $$@
endef
$(foreach s,$(HUD_SRC) $(SHARED_SRC) $(IMGUI_SRC) $(filter %.cpp,$(UPSTREAM_SRC)),$(eval $(call compile,$s)))

$(OBJ)/%.cc.o: %.cc
	@mkdir -p $(@D)
	$(CXX) $(HUD_FLAGS) -c $< -o $@

# -z defs: a symbol left unresolved would only show when the game fails to load the library.
$(OUT)/libserver.so: $(HUD_OBJS) $(IMGUI_OBJS) $(UPSTREAM_OBJS)
	$(CXX) -shared -pthread -Wl,-z,defs -Wl,-Bsymbolic-functions -o $@ $^ $(LIB_DIRS) -Wl,--start-group $(LIBS) -Wl,--end-group

$(OUT)/libcsdm_vulkan_layer.so: $(VULKAN_LAYER_SRC_FILES) $(wildcard vulkan-layer/*.h ui/*.h hud_layer.h)
	@mkdir -p $(@D)
	$(CXX) $(VULKAN_LAYER_CXXFLAGS) -o $@ $(VULKAN_LAYER_INCLUDE_DIRS) $(VULKAN_LAYER_SRC_FILES) $(VULKAN_LAYER_LIBS)

-include $(HUD_OBJS:.o=.d) $(IMGUI_OBJS:.o=.d) $(UPSTREAM_OBJS:.o=.d)
