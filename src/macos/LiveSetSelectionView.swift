import SwiftUI

struct LiveSetSelectionView: View {
    let choice: LiveSetChoice
    let open: (URL) -> Void
    let cancel: () -> Void
    @State private var selected: URL?

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text("Choose a Live Set").font(.headline)
            Text("This project contains multiple Live Sets.").foregroundStyle(.secondary)
            List(choice.candidates, id: \.self, selection: $selected) { file in
                Text(file.lastPathComponent).help(file.path).tag(file)
            }
            .frame(height: 180)
            HStack {
                Spacer()
                Button("Cancel", action: cancel).keyboardShortcut(.cancelAction)
                Button("Open") {
                    if let selected { open(selected) }
                }
                .keyboardShortcut(.defaultAction)
                .disabled(selected == nil)
            }
        }
        .padding(24)
        .frame(width: 420)
    }
}
