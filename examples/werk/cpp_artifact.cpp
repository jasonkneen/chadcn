// SPDX-License-Identifier: MIT
#include "cpp_artifact.hpp"
#include "widget_plugins.hpp"
#include "acp.hpp"
#include <shadcn/inline_artifact.hpp>
#include <QRegularExpression>

namespace werkapp {
namespace {
using shadcn::InlineArtifact;
// Never interpret a filename supplied by a model as a local filesystem path.
QString fileName(const QString& info, qsizetype index) {
    static const QRegularExpression name(R"((?:^|[\s="'/])([A-Za-z0-9_][A-Za-z0-9_.-]{0,100}\.(?:cpp|cc|cxx|c\+\+))(?=$|[\s"']))",
                                         QRegularExpression::CaseInsensitiveOption);
    const auto match = name.match(info);
    if (match.hasMatch()) return match.captured(1);
    return index ? QString("main-%1.cpp").arg(index+1) : QString("main.cpp");
}
QString bounded(const QString& text) {
    constexpr qsizetype limit = 64 * 1024;
    return text.size() <= limit ? text : text.left(limit) + "\n… output truncated";
}
InlineArtifact::Result resultFor(const QJsonObject& data) {
    QStringList messages;
    for (const auto& key : {"diagnostics","stderr"}) {
        const auto value=data[key].toString().trimmed();
        if (!value.isEmpty()) messages << bounded(value);
    }
    return {bounded(data["stdout"].toString()),messages.join('\n'),bounded(data["error"].toString()),
            data["exitCode"].toInt(-1),data["compileMs"].toDouble(-1),data["runMs"].toDouble(-1)};
}
}

QList<CppFence> cppFences(const QString& text, qsizetype firstOrdinal) {
    // Consume *all* fences so a nested example inside another language isn't
    // mistaken for a runnable artifact. Only closed C++ blocks qualify.
    static const QRegularExpression language(R"(^(?:cpp|c\+\+|cxx|cc)(?:23)?(?:\s|$))",
                                             QRegularExpression::CaseInsensitiveOption);
    QList<CppFence> result;
    QString marker, info;
    qsizetype start=0, content=0;
    for (qsizetype at=0; at<text.size();) {
        auto end=text.indexOf('\n',at);
        if (end<0) end=text.size();
        const auto line=QStringView(text).sliced(at,end-at).trimmed();
        const auto next=end<text.size() ? end+1 : end;
        if (!line.isEmpty() && (line.front()=='`' || line.front()=='~')) {
            qsizetype count=1;
            while (count<line.size() && line[count]==line.front()) ++count;
            if (marker.isEmpty() && count>=3) {
                start=at;
                content=next;
                marker=line.first(count).toString();
                info=line.sliced(count).trimmed().toString();
            } else if (!marker.isEmpty() && line.front()==marker.front() && count>=marker.size() && count==line.size()) {
                if (language.match(info).hasMatch()) {
                    auto code=text.mid(content,at-content).replace("\r\n","\n");
                    if (code.endsWith('\n')) code.chop(1);
                    if (!code.trimmed().isEmpty()) result.append({start,next,fileName(info,firstOrdinal+result.size()),code});
                }
                marker.clear();
            }
        }
        at=next;
    }
    return result;
}

QString cppArtifactRequest(const QString& task) {
    // The host supplies the live skill, public headers and installed widget tags.
    // Keep the protocol here, not a second, incomplete list of available UI.
    return QStringLiteral(
        "Create a Werk C++ artifact for the following request. Return one complete C++23 program with main() "
        "in a closed ```cpp filename.cpp Markdown fence. Use #include <shadcn/artifact.hpp> and "
        "using namespace shadcn::artifact; compose controls and render once. For example: "
        "render(card(\"Workflow\", \"\", canvas(node(\"a\", \"Read\", 0, 0) + node(\"b\", \"Write\", 300, 0) + edge(\"a\", \"b\")))); "
        "Use render(sketch()) for freehand drawing. Follow the live library guide. Do not run commands or write files.\n\n") + task;
}

InlineArtifact* cppArtifact(const CppFence& fence, const QJsonObject& saved, std::function<void(QJsonObject)> changed) {
    auto* card=new InlineArtifact;
    enableInstalledWidgets(*card);
    card->setObjectName("werkCppArtifact");
    card->setSource(saved["source"].toString(fence.source),fence.name);
    if (saved["result"].isObject()) {
        card->setResult(resultFor(saved["result"].toObject()));
        card->restoreControlState(saved["controls"].toObject());
    }
    // Keep one copy of the selected output. Edits to a graph or drawing do not
    // rewrite the program, rerun it or discard the saved compiler diagnostics.
    card->setProperty("werkResult",saved["result"].toObject());
    QObject::connect(card,&InlineArtifact::controlStateChanged,card,[card,changed] {
        changed({{"source",card->source()},{"result",card->property("werkResult").toJsonObject()},
                 {"controls",card->controlState()}});
    });
    QObject::connect(card,&InlineArtifact::sourceChanged,card,[changed](const QString& source) {
        changed({{"source",source}});
    });
    QObject::connect(card,&InlineArtifact::runRequested,card,[card,changed](quint64 ticket,const QString& source) {
        serviceRequest(card,"compile",{{"source",source}},[card,ticket,changed,source](const QJsonObject& result) {
            if (!card->finish(ticket,resultFor(result))) return;
            QJsonObject output;
            for (const auto& key : {"stdout","stderr","diagnostics","error","compileMs","runMs","exitCode"}) {
                const auto value=result.value(key);
                if (value.isDouble()) output[key]=value;
                else if (value.isString()) output[key]=bounded(value.toString());
            }
            card->setProperty("werkResult",output);
            changed({{"source",source},{"result",output},{"controls",card->controlState()}});
        },[card,ticket](const QJsonObject& event) {
            const auto stage=event["stage"].toString();
            card->setProgress(ticket,stage=="loading" ? "Loading FTL…" : stage=="running" ? "Running in WebAssembly…" : "Compiling with FTL…");
        });
    });
    return card;
}
} // namespace werkapp
