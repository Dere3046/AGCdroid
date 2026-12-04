CC ?= gcc
NVER ?= \\\"agcdroid\\\"
CORE := Validation Luminary131 Luminary099 Comanche055 Colossus249
MISSIONS := $(patsubst %/Makefile,%,$(filter-out yaYUL/Makefile Tools/Makefile,$(wildcard */Makefile)))

.PHONY: all core missions tools yayul clean $(MISSIONS)

all: core

core: $(CORE)

missions: $(MISSIONS)

yayul:
	$(MAKE) -C yaYUL NATIVE=yes cc=$(CC) NVER=$(NVER)

tools:
	$(MAKE) -C Tools cc=$(CC) NVER=$(NVER)

$(MISSIONS): yayul tools
	$(MAKE) -C $@ GEN_HTML=no

clean:
	$(MAKE) -C yaYUL clean
	$(MAKE) -C Tools clean
	for d in $(MISSIONS); do \
		$(MAKE) -C "$$d" clean >/dev/null 2>&1 || true; \
	done
