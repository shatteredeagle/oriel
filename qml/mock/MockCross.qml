// SPDX-License-Identifier: MIT
import QtQuick

// Stand-in for abp::CrossFormatService: the "which format moved last" answer is scripted by the test or the render scene.
QtObject {
    property bool enabled: true
    // what resolve() answers: winner "audio" | "ebook" | "none", convert true when the other format should adopt
    property var answer: ({ winner: "ebook", convert: true, margin: 3600000, audioSec: 0, ebookLocation: "epubcfi(/6/10!/4/2/1:5)", reason: "ebook-newer" })
    property bool manual: false             // true: the test calls answerNow() itself
    property var asked: []                  // book ids resolve() was asked about
    property var declines: []               // {id, winner}
    signal resolved(string tag, var result)
    function resolve(id, tag) {
        asked = asked.concat([id])
        if (!manual) answerNow(tag)
    }
    function answerNow(tag) { var t = tag; Qt.callLater(function () { resolved(t, answer) }) }
    function decline(id, winner) { declines = declines.concat([{ id: id, winner: winner }]) }
}
