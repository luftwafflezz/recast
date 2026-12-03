#pragma once

#include <QByteArray>
#include <QList>
#include <QRect>
#include <QSize>

#include <cmath>

// A minimal Blu-ray subtitle (PGS, .sup) writer, so that picture subtitles can
// be made without outside tools: FFmpeg cannot turn text into a picture
// subtitle. Each cue shows one solid bright rectangle with a dark border.
struct PgsCue {
    double start = 0;   // seconds
    double end = 0;
    QRect box;          // where the rectangle sits on the subtitle canvas
};

inline void appendBigEndian(QByteArray& data, quint32 value, int bytes)
{
    for (int shift = (bytes - 1) * 8; shift >= 0; shift -= 8)
        data.append(char((value >> shift) & 0xff));
}

// Segment header: "PG", presentation and decoding time (90 kHz), type, size.
inline void appendPgsSegment(QByteArray& data, double time, quint8 type, const QByteArray& payload)
{
    data.append("PG");
    appendBigEndian(data, quint32(std::llround(time * 90000.0)), 4);
    appendBigEndian(data, 0, 4);
    data.append(char(type));
    appendBigEndian(data, quint32(payload.size()), 2);
    data.append(payload);
}

// One run of a palette entry in PGS run-length coding (entry 0 is transparent).
inline void appendPgsRun(QByteArray& data, int length, quint8 colour)
{
    while (length > 0) {
        const int run = qMin(length, 16383);
        if (colour != 0 && run < 3) {
            for (int i = 0; i < run; ++i)
                data.append(char(colour));
        } else {
            data.append(char(0));
            const quint8 flags = colour == 0 ? 0x00 : 0x80;
            if (run < 64) {
                data.append(char(flags | run));
            } else {
                data.append(char(flags | 0x40 | (run >> 8)));
                data.append(char(run & 0xff));
            }
            if (colour != 0)
                data.append(char(colour));
        }
        length -= run;
    }
}

inline QByteArray pgsFile(const QSize& canvas, const QList<PgsCue>& cues)
{
    constexpr quint8 kPcs = 0x16, kWds = 0x17, kPds = 0x14, kOds = 0x15, kEnd = 0x80;
    constexpr quint8 kBright = 1, kDark = 2;
    constexpr int kBorder = 4;
    QByteArray file;
    int composition = 0;
    for (const PgsCue& cue : cues) {
        const QRect& box = cue.box;
        // Presentation composition: an epoch start showing object 0, or an empty one that clears the screen.
        auto pcs = [&](bool show) {
            QByteArray p;
            appendBigEndian(p, quint32(canvas.width()), 2);
            appendBigEndian(p, quint32(canvas.height()), 2);
            p.append(char(0x10));                          // frame rate (not used)
            appendBigEndian(p, quint32(composition++), 2);
            p.append(char(show ? 0x80 : 0x00));            // epoch start / normal
            p.append(char(0x00));                          // not a palette-only update
            p.append(char(0x00));                          // palette 0
            p.append(char(show ? 1 : 0));                  // composition objects
            if (show) {
                appendBigEndian(p, 0, 2);                  // object 0
                p.append(char(0));                         // window 0
                p.append(char(0x00));                      // not cropped
                appendBigEndian(p, quint32(box.x()), 2);
                appendBigEndian(p, quint32(box.y()), 2);
            }
            return p;
        };
        QByteArray wds;
        wds.append(char(1));                               // one window
        wds.append(char(0));
        appendBigEndian(wds, quint32(box.x()), 2);
        appendBigEndian(wds, quint32(box.y()), 2);
        appendBigEndian(wds, quint32(box.width()), 2);
        appendBigEndian(wds, quint32(box.height()), 2);

        QByteArray pds;
        pds.append(char(0));                               // palette 0, version 0
        pds.append(char(0));
        const quint8 entries[][5] = {{kBright, 235, 128, 128, 255}, {kDark, 16, 128, 128, 255}};   // id Y Cr Cb A
        for (const auto& entry : entries)
            pds.append(reinterpret_cast<const char*>(entry), 5);

        QByteArray rle;
        for (int y = 0; y < box.height(); ++y) {
            if (y < kBorder || y >= box.height() - kBorder) {
                appendPgsRun(rle, box.width(), kDark);
            } else {
                appendPgsRun(rle, kBorder, kDark);
                appendPgsRun(rle, box.width() - 2 * kBorder, kBright);
                appendPgsRun(rle, kBorder, kDark);
            }
            rle.append(2, char(0));                        // end of line
        }
        QByteArray ods;
        appendBigEndian(ods, 0, 2);                        // object 0, version 0
        ods.append(char(0));
        ods.append(char(0xc0));                            // first and last fragment
        appendBigEndian(ods, quint32(rle.size() + 4), 3);  // data length includes the size
        appendBigEndian(ods, quint32(box.width()), 2);
        appendBigEndian(ods, quint32(box.height()), 2);
        ods.append(rle);

        appendPgsSegment(file, cue.start, kPcs, pcs(true));
        appendPgsSegment(file, cue.start, kWds, wds);
        appendPgsSegment(file, cue.start, kPds, pds);
        appendPgsSegment(file, cue.start, kOds, ods);
        appendPgsSegment(file, cue.start, kEnd, QByteArray());
        appendPgsSegment(file, cue.end, kPcs, pcs(false));
        appendPgsSegment(file, cue.end, kWds, wds);
        appendPgsSegment(file, cue.end, kEnd, QByteArray());
    }
    return file;
}
