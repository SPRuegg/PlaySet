import SwiftUI

struct SectionFrame {
    let section: LoadedSection?
    let rect: CGRect
    let active: Bool

    var outline: Path {
        Path(roundedRect: rect, cornerRadius: min(TrackTimelineLayout.frameRadius, rect.width / 2))
    }

    func drawBackground(in context: inout GraphicsContext) {
        context.fill(outline, with: .color(Color(white: active ? 31 / 255 : 27 / 255)))
    }

    func drawBorder(in context: inout GraphicsContext) {
        context.stroke(outline, with: .color(Color(white: 64 / 255)), lineWidth: 1)
    }

    func drawName(in context: inout GraphicsContext) {
        guard let section, !section.name.isEmpty else { return }
        let height: CGFloat = 20
        let padding: CGFloat = 8
        let inset = min(12, rect.width / 10)
        let available = rect.width - inset * 2
        let textWidth = available - padding * 2
        guard textWidth > 0 else { return }
        guard var text = fittedText(section.name, width: textWidth, context: context) else { return }
        text.shading = .color(Color(white: active ? 238 / 255 : 200 / 255))
        let measured = text.measure(in: CGSize(width: textWidth, height: height))
        let pill = CGRect(x: rect.minX + inset, y: rect.minY - height / 2,
                          width: min(available, measured.width + padding * 2), height: height)
        let outline = Path(roundedRect: pill, cornerRadius: height / 2)
        context.fill(outline, with: .color(Color(white: active ? 48 / 255 : 32 / 255)))
        context.stroke(outline, with: .color(Color(white: active ? 129 / 255 : 74 / 255)), lineWidth: 1)
        var clipped = context
        let label = CGRect(x: pill.minX + padding, y: rect.minY - measured.height / 2,
                           width: pill.width - padding * 2, height: measured.height)
        clipped.clip(to: Path(label))
        clipped.draw(text, in: label)
    }

    private func fittedText(_ name: String, width: CGFloat,
                            context: GraphicsContext) -> GraphicsContext.ResolvedText? {
        let font = Font.system(size: 12, weight: .medium)
        let unconstrained = CGSize(width: CGFloat.infinity, height: CGFloat.infinity)
        let full = context.resolve(Text(name).font(font))
        if full.measure(in: unconstrained).width <= width { return full }
        let ellipsis = "..."
        guard context.resolve(Text(ellipsis).font(font)).measure(in: unconstrained).width <= width else { return nil }
        let characters = Array(name)
        var lower = 0
        var upper = characters.count
        while lower < upper {
            let middle = lower + (upper - lower + 1) / 2
            let candidate = context.resolve(Text(String(characters.prefix(middle)) + ellipsis).font(font))
            if candidate.measure(in: unconstrained).width <= width { lower = middle }
            else { upper = middle - 1 }
        }
        return context.resolve(Text(String(characters.prefix(lower)) + ellipsis).font(font))
    }
}
