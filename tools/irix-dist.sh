#!/bin/sh
# Build an IRIX inst package (tardist) of ttr in the guest: tools/irix-dist.sh
#
# Builds ttr, ttrt, ttrc, ttre, ttrcode, ttra, ttrv, ttrp, ttrm, ttrn and ttrf with MIPSpro (tools/irix-build.sh),
# stages the files under /tmp/ttr-dist/root in the guest, writes the idb (sorted on fields 5
# and 6, as gendist requires), runs gendist with dist/irix/ttr.spec and
# bundles build-irix/ttr-VERSION.tardist. Install it in IRIX with
#   inst -f ttr-VERSION.tardist        (or: inst -a -f DIR -I ttr)
# See the irix-inst-packaging skill for the formats.
ROOT=`dirname "$0"`/..
VERSION=${VERSION:-`date +%Y%m%d`}
SH="python3 $ROOT/tools/irix-sh.py --timeout 1800"

"$ROOT/tools/irix-build.sh" build-irix/ttr build-irix/ttrt build-irix/ttrc \
    build-irix/ttre build-irix/ttrcode build-irix/ttra build-irix/ttrv build-irix/ttrp \
    build-irix/ttrm build-irix/ttrn build-irix/ttrf || exit 1

# The idb: type mode owner group target source subsystem [attributes].
IDB="$ROOT/build-irix/ttr.idb"
{
    echo "f 0755 root sys usr/bin/ttr usr/bin/ttr ttr.sw.wm"
    echo "f 0755 root sys usr/bin/ttrt usr/bin/ttrt ttr.sw.term"
    echo "f 0755 root sys usr/bin/ttrc usr/bin/ttrc ttr.sw.commander"
    echo "f 0755 root sys usr/bin/ttre usr/bin/ttre ttr.sw.commander"
    echo "f 0755 root sys usr/bin/ttrcode usr/bin/ttrcode ttr.sw.code"
    echo "f 0755 root sys usr/bin/ttra usr/bin/ttra ttr.sw.code"
    echo "f 0755 root sys usr/bin/ttrv usr/bin/ttrv ttr.sw.viewer"
    echo "f 0755 root sys usr/bin/ttrp usr/bin/ttrp ttr.sw.paint"
    echo "f 0755 root sys usr/bin/ttrm usr/bin/ttrm ttr.sw.compare"
    echo "f 0755 root sys usr/bin/ttrn usr/bin/ttrn ttr.sw.notepad"
    # On the Icon Catalog's Games page (iconbookedit makes the page if
    # IRIX has none), as the chocolate-doom and tyrquake packages do.
    echo "f 0755 root sys usr/bin/ttrf usr/bin/ttrf ttr.sw.game" \
         "exitop(\"iconbookedit -add \\\"Category:File Name:/usr/bin/ttrf\\\" -syspage Games\")" \
         "removeop(\"iconbookedit -remove \\\"Category:File Name:/usr/bin/ttrf\\\" -syspage Games\")"
    for f in "$ROOT"/data/ttrp/effects/*.effect; do
        rel=usr/share/ttr/ttrp/effects/`basename "$f"`
        echo "f 0644 root sys $rel $rel ttr.sw.paint"
    done
    # Nothing on IRIX is called tc (Linux has iproute2's): a link too.
    echo "l 0777 root sys usr/bin/tc usr/bin/tc ttr.sw.commander symval(ttrc)"
    echo "f 0644 root sys usr/share/ttrc/tc.sh usr/share/ttrc/tc.sh ttr.sw.commander"
    echo "f 0644 root sys usr/share/ttrc/tc.csh usr/share/ttrc/tc.csh ttr.sw.commander"
    for f in "$ROOT"/data/schemes/ttr/* "$ROOT"/data/schemes/irix/*; do
        rel=usr/share/ttr/schemes/`basename \`dirname "$f"\``/`basename "$f"`
        echo "f 0644 root sys $rel $rel ttr.sw.wm"
    done
    for f in "$ROOT"/data/schemes/text/*; do
        rel=usr/share/ttr/schemes/text/`basename "$f"`
        echo "f 0644 root sys $rel $rel ttr.sw.code"
    done
    # The fonts make install copies: TW_FONTS in the Makefile.
    fonts=`make -s -C "$ROOT" tw-fonts`
    for f in $fonts third_party/misc-misc/COPYING; do
        rel=usr/share/ttr/fonts/`basename "$f"`
        echo "f 0644 root sys $rel $rel ttr.sw.term"
    done
    # terminfo is compiled on the target, into the system directory.
    echo "f 0644 root sys usr/share/ttr/ttrt.ti usr/share/ttr/ttrt.ti ttr.sw.term" \
         "exitop(\"TERMINFO=\$rbase/usr/share/lib/terminfo tic \$rbase/usr/share/ttr/ttrt.ti\")" \
         "removeop(\"rm -f \$rbase/usr/share/lib/terminfo/t/ttrt \$rbase/usr/share/lib/terminfo/x/xterm-ttrt\")"
    echo "f 0644 root sys usr/lib/X11/app-chests/ttrt.chest usr/lib/X11/app-chests/ttrt.chest ttr.sw.term"
    echo "f 0644 root sys usr/lib/X11/app-chests/ttrv.chest usr/lib/X11/app-chests/ttrv.chest ttr.sw.viewer"
    echo "f 0644 root sys usr/lib/X11/app-chests/ttrcode.chest usr/lib/X11/app-chests/ttrcode.chest ttr.sw.code"
    echo "f 0644 root sys usr/lib/X11/app-chests/ttrp.chest usr/lib/X11/app-chests/ttrp.chest ttr.sw.paint"
    echo "f 0644 root sys usr/lib/X11/app-chests/ttrc.chest usr/lib/X11/app-chests/ttrc.chest ttr.sw.commander"
    echo "f 0644 root sys usr/lib/X11/app-chests/ttra.chest usr/lib/X11/app-chests/ttra.chest ttr.sw.code"
    echo "f 0644 root sys usr/lib/X11/app-chests/ttrm.chest usr/lib/X11/app-chests/ttrm.chest ttr.sw.compare"
    echo "f 0644 root sys usr/lib/X11/app-chests/ttrn.chest usr/lib/X11/app-chests/ttrn.chest ttr.sw.notepad"
    echo "f 0644 root sys usr/lib/X11/app-chests/ttrf.chest usr/lib/X11/app-chests/ttrf.chest ttr.sw.game"
    # Desktop icons: a filetype rule on each program's tag, with its icon
    # (dist/irix/*.fti, made by tools/svg2fti.py), in install/ where SGI
    # wants vendor rules; the desktop's database is rebuilt on install and
    # removal, after deleting the copies older packages put in local/.
    # ttre's rule is in ttrc.ftr, with ttrc's.
    for p in ttr:wm ttrt:term ttrc:commander ttre:commander ttrcode:code ttra:code \
             ttrv:viewer ttrp:paint ttrm:compare ttrn:notepad ttrf:game; do
        n=`echo $p | cut -d: -f1`; s=ttr.sw.`echo $p | cut -d: -f2`
        echo "f 0644 root sys usr/lib/filetype/install/iconlib/$n.fti" \
             "usr/lib/filetype/install/iconlib/$n.fti $s"
        [ -f "$ROOT/dist/irix/$n.ftr" ] || continue
        echo "f 0644 root sys usr/lib/filetype/install/$n.ftr usr/lib/filetype/install/$n.ftr $s" \
             "exitop(\"rm -f \$rbase/usr/lib/filetype/local/$n.ftr \$rbase/usr/lib/filetype/local/iconlib/$n.fti; cd \$rbase/usr/lib/filetype && make\")" \
             "removeop(\"cd \$rbase/usr/lib/filetype && make\")"
    done
} > "$IDB"

sed "s/VERSION/$VERSION/g" "$ROOT/dist/irix/ttr.spec" > "$ROOT/build-irix/ttr.spec"

# Each command does its own cd: irix-sh.py runs long lines from a script,
# where a cd would not carry over to the next command.
IN="cd /tmp/ttr-dist/root &&"
$SH run \
"rm -rf /tmp/ttr-dist && mkdir -p /tmp/ttr-dist/root/usr/bin /tmp/ttr-dist/out" \
"$IN mkdir -p usr/share/ttr/fonts usr/share/ttr/schemes/ttr usr/share/ttr/schemes/irix usr/share/ttr/schemes/text usr/share/ttr/ttrp/effects" \
"$IN mkdir -p usr/share/ttrc usr/lib/X11/app-chests usr/lib/filetype/install/iconlib" \
"$IN cd /shared/build-irix && cp ttr ttrt ttrc ttre ttrcode ttra ttrv ttrp ttrm ttrn ttrf /tmp/ttr-dist/root/usr/bin/" \
"$IN cd usr/bin && strip ttr ttrt ttrc ttre ttrcode ttra ttrv ttrp ttrm ttrn ttrf && ln -s ttrc tc" \
"$IN /usr/sbin/tag 0x54545252 usr/bin/ttr; /usr/sbin/tag 0x54545254 usr/bin/ttrt; /usr/sbin/tag 0x54544344 usr/bin/ttrcode; /usr/sbin/tag 0x54545256 usr/bin/ttrv; /usr/sbin/tag 0x54545250 usr/bin/ttrp" \
"$IN /usr/sbin/tag 0x54545243 usr/bin/ttrc; /usr/sbin/tag 0x54545245 usr/bin/ttre; /usr/sbin/tag 0x54545241 usr/bin/ttra; /usr/sbin/tag 0x5454524d usr/bin/ttrm; /usr/sbin/tag 0x5454524e usr/bin/ttrn; /usr/sbin/tag 0x54545246 usr/bin/ttrf" \
"$IN cp /shared/data/ttrc/tc.sh /shared/data/ttrc/tc.csh usr/share/ttrc/" \
"$IN cp /shared/data/schemes/ttr/* usr/share/ttr/schemes/ttr/" \
"$IN cp /shared/data/schemes/irix/* usr/share/ttr/schemes/irix/" \
"$IN cp /shared/data/schemes/text/* usr/share/ttr/schemes/text/" \
"$IN cp /shared/data/ttrp/effects/*.effect usr/share/ttr/ttrp/effects/" \
"$IN for f in \`awk '\$7 == \"ttr.sw.term\" { print \$5 }' /shared/build-irix/ttr.idb | grep fonts/\`; do cp /shared/third_party/misc-misc/\`basename \$f\` \$f; done" \
"$IN cp /shared/data/ttrt.ti usr/share/ttr/ttrt.ti && cp /shared/dist/irix/*.chest usr/lib/X11/app-chests/" \
"$IN cp /shared/dist/irix/*.ftr usr/lib/filetype/install/ && cp /shared/dist/irix/*.fti usr/lib/filetype/install/iconlib/" \
"cd /tmp/ttr-dist && sort -k 5,6 /shared/build-irix/ttr.idb -o ttr.idb && /usr/sbin/gendist -sbase root -idb ttr.idb -spec /shared/build-irix/ttr.spec -dist out 2>&1 | tail -5" \
"cd /tmp/ttr-dist/out && ls -l && tar cf /shared/build-irix/ttr-$VERSION.tardist * && ls -l /shared/build-irix/ttr-$VERSION.tardist"
