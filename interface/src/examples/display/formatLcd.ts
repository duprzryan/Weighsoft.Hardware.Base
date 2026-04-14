/** Match firmware DisplayService::formatCentered16 (16-column LCD row). */
export function formatCentered16(value: string): string {
  let trimmed = (value || '').trim();
  if (trimmed.length > 16) {
    trimmed = trimmed.substring(0, 16);
  }
  let leftPadding = Math.floor((16 - trimmed.length) / 2);
  if (leftPadding < 0) {
    leftPadding = 0;
  }
  let out = ' '.repeat(leftPadding) + trimmed;
  while (out.length < 16) {
    out += ' ';
  }
  return out.substring(0, 16);
}
