#
# @(#)Makefile
#
# Modification History:
#

# Makefile for Linux platform

TARGET = libRBLog.a
SOURCE = RBLog.o RBLogWriter.o

DIR = $(shell pwd)
UNAME = $(shell uname)

TMPDIR = $(DIR)/../tmp
LIBDIR = ../lib
HEADERDIR = ../include

CC = gcc
CCFLAG = -Wall -g -std=c11 -O3 -finline-limit=3600 -fpic -ldl -D_GNU_SOURCE

INCLUDEDIR = -I. -I$(HEADERDIR) -I$(DIR)/../../NuLib/include/ -I$(DIR)/../../RingBuf/include/
LIBS = -lpthread -lm
COMPILE = $(CC) $(INCLUDEDIR) $(CCFLAG) $(LIBS)

AR = ar
AFLAG = rv

.PHONY: all clean measure

all: init $(TMPDIR)/$(TARGET)
	@echo "---- end of build ----"

init:
	@if [ ! -d $(TMPDIR) ]; \
	then \
		mkdir -p $(TMPDIR); \
	fi
	@if [ ! -d $(LIBDIR) ]; \
	then \
		mkdir -p  $(LIBDIR); \
	fi
	@if [ ! -d $(HEADERDIR) ]; \
	then \
		mkdir -p  $(HEADERDIR); \
	fi

measure: CCFLAG+=-DMEASURE
measure: clean all

%/$(TARGET): $(SOURCE)
	@echo "---- build $@ library ----"
	cd $* ; $(AR) $(AFLAG) $@ $^ 1> /dev/null
	@ranlib $@
	@echo .

%.o: %.c
	@echo "---- Compile $< ----"
	$(COMPILE) -o $(TMPDIR)/$@ -c $<
	@echo .

clean:
	@echo "---- clean all object file ----"
	cd $(TMPDIR) ; rm -f $(SOURCE) $(TARGET)

install: all
	cd $(DIR)
	@echo "Install libraries ... $(LIBDIR)" ; \
	echo "Install libraries ... $(TARGET)" ; \
	echo "cp $(TMPDIR)/$(TARGET) $(LIBDIR)/"; \
	cp -p $(TMPDIR)/$(TARGET) $(LIBDIR)/. ; \
	echo "Install headers ... " ; \
	echo "cp *.h $(HEADERDIR)"; \
	cp -p *.h $(HEADERDIR)

