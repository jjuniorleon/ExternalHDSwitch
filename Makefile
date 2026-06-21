#---------------------------------------------------------------------------------
# CLEAR VARIABLES
#---------------------------------------------------------------------------------
# Clear implicit rules
.SUFFIXES:

#---------------------------------------------------------------------------------
# TARGET CONFIGURATION
#---------------------------------------------------------------------------------
TARGET      :=  sys-usbredir
TITLE_ID    :=  420000000000FF00
VERSION     :=  1.0.0

#---------------------------------------------------------------------------------
# DIRECTORIES
#---------------------------------------------------------------------------------
BUILD       :=  build
SOURCE      :=  src
DATA        :=  data
INCLUDES    :=  include

#---------------------------------------------------------------------------------
# COMPILER CONFIGURATION (devkitPro / devkitA64)
#---------------------------------------------------------------------------------
ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

include $(DEVKITPRO)/libnx/switch_rules

CC      := aarch64-none-elf-gcc
CXX     := aarch64-none-elf-g++
OBJCOPY := aarch64-none-elf-objcopy
AS      := aarch64-none-elf-as
LD      := aarch64-none-elf-g++

#---------------------------------------------------------------------------------
# COMPILER AND LINKER FLAGS
#---------------------------------------------------------------------------------
ARCH    :=  -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE

CFLAGS  :=  -g -Wall -O3 -ffunction-sections \
            $(ARCH) \
            -D__SWITCH__ -D__SYSMODULE__

CXXFLAGS:=  $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++20

ASFLAGS :=  -g $(ARCH)

LDFLAGS =   -specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBS    :=  -lusbhsfs -lnx
#---------------------------------------------------------------------------------
# INCLUDES & SOURCES
#---------------------------------------------------------------------------------
INCLUDE :=  -I$(INCLUDES) -I$(DEVKITPRO)/libnx/include -I$(DEVKITPRO)/portlibs/switch/include -I$(SOURCE)
LIBDIRS :=  -L$(DEVKITPRO)/libnx/lib -L$(DEVKITPRO)/portlibs/switch/lib
# Find all source files recursively
SOURCES :=  $(shell find $(SOURCE) -name '*.cpp' -o -name '*.c')
OFILES  :=  $(patsubst $(SOURCE)/%,$(BUILD)/%.o,$(SOURCES))

#---------------------------------------------------------------------------------
# RULES
#---------------------------------------------------------------------------------
.PHONY: all clean

all: $(TARGET).nso

$(TARGET).nso: $(TARGET).elf
	@elf2nso $< $@
	@echo "Built: $@"

$(TARGET).elf: $(OFILES)
	@mkdir -p $(dir $@)
	$(LD) $(LDFLAGS) $(LIBDIRS) $^ $(LIBS) -o $@

$(BUILD)/%.cpp.o: $(SOURCE)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INCLUDE) -c $< -o $@

$(BUILD)/%.c.o: $(SOURCE)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDE) -c $< -o $@

clean:
	@rm -rf $(BUILD) $(TARGET).elf $(TARGET).nso *.map
	@echo "Cleaned build directory"
