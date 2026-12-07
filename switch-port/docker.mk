# build via official devkitPro docker image (no local toolchain needed)
IMAGE := devkitpro/devkita64:latest

.PHONY: all clean
all:
	docker run --rm -v "$$(pwd)":/project -w /project $(IMAGE) make -j$$(nproc)

clean:
	docker run --rm -v "$$(pwd)":/project -w /project $(IMAGE) make clean
