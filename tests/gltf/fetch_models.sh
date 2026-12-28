#!/usr/bin/env bash
# Fetches Khronos' sample models, which zig build check-models loads
# (architecture.md, Testing), into tests/gltf/models/, which git ignores: they
# are never committed. They are glTF-Sample-Assets' at one commit, 656 MB: of
# each model the smallest variant that cog reads, those that try a form of the
# file, embedded, quantized, meshopt and WebP, and its screenshot. Those in
# Draco and Basis Universal, which cog does not read, are left out.
#
#   tests/gltf/fetch_models.sh
#
# Each file is checked by the hash git gives it in that commit, and has its name
# only once it is whole. Run again, it fetches only what is missing or damaged.
# It needs curl and git, and runs nothing of what it fetches.
set -euo pipefail
export LC_ALL=C # so that a path is read byte by byte
repository=KhronosGroup/glTF-Sample-Assets
commit=6927e3f720516e33929f0361d564a2c075f4b3d2
mkdir -p "$(dirname "$0")/models"
cd "$(dirname "$0")/models"

# Plain requests, whatever the user's own .curlrc adds to theirs. One that is
# cut, or that the server asks to wait with, is made again, after as long as it
# says.
fetch() {
  curl --disable --fail --location --proto '=https' --proto-redir '=https' --retry 8 --retry-connrefused \
    --connect-timeout 30 --speed-limit 1000 --speed-time 60 "$@"
}

# From GitHub's list of the commit's files, in JSON: "hash path" of each file to
# fetch, a line each.
choose_files() {
  awk '
    function get_field(name) {
      if (!match($0, "\"" name "\": *(\"[^\"]*\"|[0-9]+)")) return ""
      value = substr($0, RSTART + length(name) + 3, RLENGTH - length(name) - 3)
      gsub(/^ *"?|"$/, "", value)
      return value
    }
    BEGIN { RS = "{" }
    {
      path = get_field("path")
      parts = split(path, part, "/")
      if (get_field("type") != "blob" || part[1] != "Models" || parts < 4) next
      # Nothing of GitHub'"'"'s is so named, and no path may lead out of the folder.
      if (path ~ /\\|\/\.\.?\//) { print "a path to refuse: " path > "/dev/stderr"; exit 1 }
      folder = part[2] "/" part[3]
      if (part[3] == "screenshot") {
        # "screenshot.jpg", or where there is none "screenshot_animated.webp".
        if (part[4] ~ /^screenshot\./ || !(part[2] in screenshot) && part[4] ~ /^screenshot/)
          screenshot[part[2]] = path
      } else if (part[3] ~ /Draco|KTX/) next
      else {
        if (!(folder in size)) model[folder] = part[2]
        size[folder] += get_field("size")
      }
      hash[path] = get_field("sha")
      folder_of[path] = folder
    }
    END {
      for (folder in size) {
        name = model[folder]
        if (!(name in smallest) || size[folder] < size[smallest[name]] ||
            size[folder] == size[smallest[name]] && folder < smallest[name])
          smallest[name] = folder
      }
      for (path in hash) {
        folder = folder_of[path]
        name = model[folder]
        if (folder in size && (smallest[name] == folder || folder ~ /-(Embedded|Quantized|Meshopt|WEBP)/))
          print hash[path], substr(path, 8)
      }
      for (name in screenshot) print hash[screenshot[name]], substr(screenshot[name], 8)
    }' "$1" | sort -k 2
}

is_whole() {
  [ -f "$2" ] && [ "$(git hash-object --no-filters -- "$2")" = "$1" ]
}

# Writes to .missing the lines of the list whose files are not there whole,
# giving its name to each that is whole beside its place.
find_missing() {
  local hash path
  while read -r hash path; do
    if is_whole "$hash" "$path"; then continue; fi
    if is_whole "$hash" "$path.part"; then mv "$path.part" "$path"; else echo "$hash $path"; fi
  done <"$list" >.missing
}

# A path as a URL has it, each byte but the plainest written as %20.
encode() {
  local path=$1 at char
  for ((at = 0; at < ${#path}; at++)); do
    char=${path:at:1}
    case $char in
      [A-Za-z0-9/._-]) printf %s "$char" ;;
      *) printf %%%02X "$(($(printf %d "'$char") & 255))" ;;
    esac
  done
}

list=.files-$commit
if [ ! -s "$list" ]; then
  echo "asking GitHub for the commit's files"
  fetch --silent --show-error --output .answer "https://api.github.com/repos/$repository/git/trees/$commit?recursive=1" ||
    { echo "GitHub gives an address 60 such answers an hour: where it refused one, run this again later" && exit 1; }
  choose_files .answer >.chosen
  rm .answer
  mv .chosen "$list"
fi

find_missing
echo "$(($(wc -l <"$list"))) files, $(($(wc -l <.missing))) of them to fetch"

# Several at once over one connection, each beside its place until it is whole.
while read -r _ path; do
  mkdir -p "$(dirname "$path")"
  printf 'url = "https://raw.githubusercontent.com/%s/%s/Models/%s"\noutput = "%s.part"\n' \
    "$repository" "$commit" "$(encode "$path")" "$path"
done <.missing >.requests
if [ -s .requests ]; then fetch --parallel --parallel-max 4 --config .requests || echo "not every file came"; fi
rm .requests

find_missing
if [ -s .missing ]; then
  echo "$(($(wc -l <.missing))) files are missing or not whole, so run this again to fetch them:"
  sed 's/^[^ ]* /  /' .missing
  exit 1
fi
echo "all are there: zig build check-models loads them"
