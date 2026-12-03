#!/bin/sh
# Builds assets/goods/<good>.png from the CC0 "496 pixel art icons for
# medieval/fantasy RPG" set (Henrique Lazarini, public domain / CC0; mirror:
# https://github.com/Allexio/Pixel-RPG-icons). Some icons are recoloured.
# Usage: tools/import_goods_icons.sh /path/to/Pixel-RPG-icons
# Needs ImageMagick 7 (magick). Goods with no icon keep the generated placeholder.
set -eu
SRC="$1/assets/minecraft/icons"
OUT="$(dirname "$0")/../assets/goods"
mkdir -p "$OUT"

find_icon() { f=$(find "$SRC" -name "$1.png" | head -1); [ -n "$f" ] || { echo "missing $1" >&2; exit 1; }; echo "$f"; }
copy() { magick "$(find_icon "$1")" "$OUT/$2.png"; }
# Multiply by a colour, keeping the outline and transparency.
tint() {
    f=$(find_icon "$1")
    magick "$f" \( +clone -fill "$3" -colorize 100 \) -compose multiply -composite \
        \( "$f" -alpha extract \) -alpha off -compose copy_opacity -composite "$OUT/$2.png"
}

tint BronzeCoin copper_pennies '#e09a60'
copy SilverCoin silver_groats
copy GoldCoin   gold_ducats
copy Bread      bread
tint Rock01     salt '#ffffff'
magick "$OUT/salt.png" -modulate 190,10 "$OUT/salt.png"
copy Fish       salted_herring
copy Green03    olive_oil
copy Red03      wine
copy Yellow03   ale
copy Leaf       tea
copy Mulberry   pepper
copy Blue01     indigo
copy Crystal01  alum
copy Fabric     linen
tint Fabric     flemish_cloth '#c0504a'
tint Fabric     silk '#e8b0d8'
copy WolfFur    sable_furs
copy SolidShell baltic_amber
copy Opal       gulf_pearls
tint SilverBar  iron_bars '#8a8f99'
tint SilverBar  copper_ingots '#e08a50'
copy Axe001     tools
copy Sword001   swords
copy Armour02   mail_hauberk
copy Bottle03   venetian_glass
copy Scroll     paper
copy Book03     illuminated_books
copy Clover     medicinal_herbs
echo "wrote $(ls "$OUT"/*.png | wc -l) icons to $OUT"
