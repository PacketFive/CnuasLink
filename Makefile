SUBDIRS := switch

all: $(SUBDIRS)

switch:
	$(MAKE) -C switch

clean:
	$(MAKE) -C switch clean

.PHONY: all clean $(SUBDIRS)
