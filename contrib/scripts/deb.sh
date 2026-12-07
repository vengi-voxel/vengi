#!/bin/bash

set -euo pipefail

DIR=$(dirname "$(readlink -f "$0")")
ROOT=$(readlink -f "$DIR/../..")

DOCKER="${DOCKER:-docker}"
BASE_IMAGE="${DEB_BASE_IMAGE:-debian:trixie}"
if [[ "$BASE_IMAGE" == debian:* ]]; then
	DEFAULT_TAG="${BASE_IMAGE#debian:}"
else
	DEFAULT_TAG="${BASE_IMAGE//[\/:]/-}"
fi
IMAGE_NAME="${DEB_DOCKER_IMAGE:-vengi-deb-builder:$DEFAULT_TAG}"
OUT_DIR="${DEB_OUT_DIR:-$ROOT/build/deb}"
CCACHE_DIR="${DEB_CCACHE_DIR:-$ROOT/build/deb-ccache}"
JOBS="${DEB_JOBS:-$(nproc)}"

usage() {
	cat <<EOF
Usage: $(basename "$0") [command]

Commands:
  build          Build the Docker builder image and create .deb packages (default)
  image          Build or update only the Docker builder image
  shell          Open an interactive shell inside the Docker builder image
  clean          Remove $OUT_DIR and $CCACHE_DIR
  help           Show this help

Environment:
  DEB_BASE_IMAGE      Base Docker image (default: debian:trixie)
  DEB_DOCKER_IMAGE    Builder image tag (default: vengi-deb-builder:$DEFAULT_TAG)
  DEB_OUT_DIR         Output directory for .deb artifacts (default: $ROOT/build/deb)
  DEB_CCACHE_DIR      Persistent ccache directory (default: $ROOT/build/deb-ccache)
  DEB_JOBS            Parallel build jobs (default: nproc = $JOBS)
  DOCKER              Docker CLI binary (default: docker)
EOF
}

build_image() {
	local ctx
	ctx=$(mktemp -d)
	trap 'rm -rf "'"$ctx"'"' RETURN
	mkdir -p "$ctx/debian"
	cp "$ROOT/contrib/installer/linux/Dockerfile.deb" "$ctx/Dockerfile"
	cp "$ROOT/debian/control" "$ctx/debian/control"
	"$DOCKER" build \
		--build-arg "BASE_IMAGE=$BASE_IMAGE" \
		-t "$IMAGE_NAME" \
		-f "$ctx/Dockerfile" \
		"$ctx"
}

prepare_dirs() {
	mkdir -p "$OUT_DIR" "$CCACHE_DIR"
	OUT_DIR=$(readlink -f "$OUT_DIR")
	CCACHE_DIR=$(readlink -f "$CCACHE_DIR")
}

build_deb() {
	build_image
	prepare_dirs
	"$DOCKER" run --rm \
		-v "$ROOT:/src:ro" \
		-v "$OUT_DIR:/out" \
		-v "$CCACHE_DIR:/ccache" \
		-e "HOST_UID=$(id -u)" \
		-e "HOST_GID=$(id -g)" \
		-e "DEB_BUILD_OPTIONS=parallel=$JOBS" \
		-e "CCACHE_DIR=/ccache" \
		"$IMAGE_NAME" \
		bash -lc '
			set -euo pipefail
			trap "chown -R \"\$HOST_UID:\$HOST_GID\" /out /ccache" EXIT
			mkdir -p /work/vengi
			tar \
				--exclude=./build \
				--exclude=./build-\* \
				--exclude=./.git \
				--exclude=./obj-\* \
				--exclude=./update_dir \
				--exclude=./android-project/app/build \
				-cf - -C /src . | tar -xf - -C /work/vengi
			if [ -e /src/.git ]; then
				ln -s /src/.git /work/vengi/.git
				git config --global --add safe.directory /work/vengi
			fi
			cd /work/vengi
			contrib/installer/linux/changelog.py docs/CHANGELOG.md > debian/changelog
			debuild --preserve-envvar=CCACHE_DIR --preserve-envvar=DEB_BUILD_OPTIONS -b -ui -uc -us
			rm -f /out/vengi*.deb /out/vengi*.ddeb /out/vengi*.buildinfo /out/vengi*.changes /out/vengi*.build
			shopt -s nullglob
			artifacts=(/work/vengi*.deb /work/vengi*.ddeb /work/vengi*.buildinfo /work/vengi*.changes /work/vengi*.build)
			if [ ${#artifacts[@]} -eq 0 ]; then
				echo "No .deb artifacts produced in /work" >&2
				exit 1
			fi
			cp -a "${artifacts[@]}" /out/
		'
	echo "Debian packages written to $OUT_DIR"
}

open_shell() {
	build_image
	prepare_dirs
	"$DOCKER" run --rm -it \
		-v "$ROOT:/src:ro" \
		-v "$OUT_DIR:/out" \
		-v "$CCACHE_DIR:/ccache" \
		-e "CCACHE_DIR=/ccache" \
		-e "DEB_BUILD_OPTIONS=parallel=$JOBS" \
		-w /src \
		"$IMAGE_NAME" \
		bash
}

clean_deb() {
	rm -rf "$OUT_DIR" "$CCACHE_DIR"
}

cmd="${1:-build}"
case "$cmd" in
	build)
		build_deb
		;;
	image)
		build_image
		;;
	shell)
		open_shell
		;;
	clean)
		clean_deb
		;;
	help|-h|--help)
		usage
		;;
	*)
		usage >&2
		exit 1
		;;
esac
