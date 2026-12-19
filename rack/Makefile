# FDAM VCV Rack 2 plugin.
# Build (MSYS2 MINGW64 shell):
#   make -C rack RACK_DIR=/c/temp/GitHub/vcv-lab/vendor/Rack-SDK
#   make -C rack RACK_DIR=... dist
# Do NOT run `make install`: it copies into the production Rack user folder.
RACK_DIR ?= ../../vcv-lab/vendor/Rack-SDK

FLAGS += -Isrc -I../dsp/include
# compile.mk appends -std=c++11 after our CXXFLAGS but EXTRA_CXXFLAGS after that.
EXTRA_CXXFLAGS += -std=c++17

SOURCES += $(wildcard src/*.cpp)

DISTRIBUTABLES += res
DISTRIBUTABLES += presets
DISTRIBUTABLES += LICENSE

all: LICENSE
LICENSE: ../LICENSE
	cp $< $@

include $(RACK_DIR)/plugin.mk
