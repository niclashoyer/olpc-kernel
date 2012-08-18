OLPCBUILDBASE	= $(srctree)/olpc

HEAD            = $(shell git log -n1 --pretty=format:%h)

# Directories
SOURCESDIR	= $(OLPCBUILDBASE)/SOURCES

# Symlink - skip EXTRAVERSION
KERNELDIR	= linux-$(VERSION).$(PATCHLEVEL).$(SUBLEVEL)

# Kernel tarball for RPM
HEADTARBALL     = $(SOURCESDIR)/olpc-$(VERSION).$(PATCHLEVEL)-$(HEAD).tar.bz2
TARBALL		= $(SOURCESDIR)/olpc-$(VERSION).$(PATCHLEVEL).tar.bz2

# What to clean out
CLEAN_FILES += $(TARBALL) $(SOURCESDIR)/$(KERNELDIR)

#
# Create a tarball out of the gittree
#
olpc-tarball $(TARBALL): $(HEADTARBALL)
	@echo "Linking tarball..."
	cd $(SOURCESDIR) && ln -sf olpc-$(VERSION).$(PATCHLEVEL)-$(HEAD).tar.bz2 olpc-$(VERSION).$(PATCHLEVEL).tar.bz2

$(HEADTARBALL):
	@echo "Making tarball..."
	mkdir -p $(SOURCESDIR) && \
	(find $(SOURCESDIR) -type f -name 'olpc-$(VERSION).$(PATCHLEVEL)-*.tar.bz2' | grep -v $(HEAD) | xargs --no-run-if-empty rm ) && \
	git archive --format=tar --prefix=$(KERNELDIR)/  HEAD | bzip2  > $(HEADTARBALL)

#
# The XO 1.75 Kernel RPM and its ingredients
#
xo_1_75-kernel-rpm:
	@echo "Please run the following command to build an XO-1.75 kernel rpm:"
	@echo "  ./olpc/buildrpm 1.75"
