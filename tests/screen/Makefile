OUT := .work/sim
LV := managed_components/lvgl__lvgl
LIB := $(patsubst %.c,$(OUT)/%.o,$(shell find $(LV)/src -name '*.c' | sort))
BASE := $(LIB) $(OUT)/main/fonts/desk_mono_11.o $(OUT)/tests/screen/sim.o
APP := $(OUT)/main/ui.o $(OUT)/main/watch.o $(OUT)/tests/scenarios.o
CPPFLAGS := -I$(LV) -Imain -Itests -include build/config/sdkconfig.h -DDESK_HOST -Dtime=sim_time '-DLV_ASSERT_HANDLER=assert(0);'
CFLAGS := -std=gnu11 -O1 -MMD -MP
LDLIBS := -lm -lz

.PHONY: run smoke
run: $(OUT)/desk
	$<
smoke: $(OUT)/smoke
	$<

$(OUT)/desk: $(APP) $(BASE)
	$(CC) $^ $(LDLIBS) -o $@
$(OUT)/smoke: $(OUT)/tests/screen/smoke.o $(BASE)
	$(CC) $^ $(LDLIBS) -o $@
$(OUT)/%.o: %.c build/config/sdkconfig.h tests/screen/Makefile
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

-include $(BASE:.o=.d) $(APP:.o=.d) $(OUT)/tests/screen/smoke.d
